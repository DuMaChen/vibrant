#include "icm45686.h"
#include "stm32f10x_spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "delay.h"
#include <stdio.h>

// -------------------------- 切换寄存器银行（基于文档4.5.9） --------------------------
void ICM45686_SetRegBank(uint8_t bank) {
    ICM45686_CS_LOW();
    Delay_us(5);  // 延长延时确保CS稳定（ICM要求更高）
    
    // 写REG_BANK_SEL寄存器（所有银行可访问此寄存器）
    ICM45686_SPI_ReadWriteByte(ICM45686_REG_BANK_SEL & 0x7F);  // 写标志：bit7=0
    ICM45686_SPI_ReadWriteByte(bank & 0x07);  // 仅低3位有效
    
    Delay_us(5);
    ICM45686_CS_HIGH();
    Delay_us(10);  // 等待银行切换完成（文档要求至少5us）
}

// -------------------------- SPI2初始化（适配ICM45686 IO特性） --------------------------
void ICM45686_SPI2_Init(void) {
    GPIO_InitTypeDef GPIO_InitStruct;
    SPI_InitTypeDef SPI_InitStruct;

    // 1. 使能时钟
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

    // 2. 配置SPI引脚（MISO无上下拉，避免与模块上拉冲突）
    // SCK(PB13)/MOSI(PB15)：复用推挽输出
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_13 | GPIO_Pin_15;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStruct);

    // MISO(PB14)：无上下拉输入（文档12.3要求）
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_14;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOB, &GPIO_InitStruct);

    // 3. 配置CS引脚（推挽输出，初始拉高）
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_12;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStruct);
    printf("ODR before: 0x%04X\n", GPIOB->ODR);
			ICM45686_CS_HIGH();
			printf("ODR after: 0x%04X\n", GPIOB->ODR);
			printf("BSRR after: 0x%04X\n", GPIOB->BSRR);

    // 4. 配置SPI参数（匹配ICM45686 SPI模式0）
    SPI_InitStruct.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStruct.SPI_Mode = SPI_Mode_Master;
    SPI_InitStruct.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStruct.SPI_CPOL = SPI_CPOL_Low;         // 模式0：空闲低
    SPI_InitStruct.SPI_CPHA = SPI_CPHA_1Edge;      // 模式0：第一个边沿采样
    SPI_InitStruct.SPI_NSS = SPI_NSS_Soft;         // 软件片选
    SPI_InitStruct.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_8;  // 4.5MHz（低于24MHz上限）
    SPI_InitStruct.SPI_FirstBit = SPI_FirstBit_MSB; // 高位先行（文档9.6要求）
    SPI_InitStruct.SPI_CRCPolynomial = 7;
    SPI_Init(SPI2, &SPI_InitStruct);

    // 5. 使能SPI2
    SPI_Cmd(SPI2, ENABLE);
}

// -------------------------- SPI单字节读写（优化时序） --------------------------
uint8_t ICM45686_SPI_ReadWriteByte(uint8_t tx_data) {
    // 等待发送缓冲区空（增加超时机制，避免死等）
    uint32_t timeout = 0xFFFF;
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET) {
        if (--timeout == 0) return 0xFF;  // 超时返回错误值
    }
    SPI_I2S_SendData(SPI2, tx_data);

    // 等待接收缓冲区非空
    timeout = 0xFFFF;
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_RXNE) == RESET) {
        if (--timeout == 0) return 0xFF;
    }
    return SPI_I2S_ReceiveData(SPI2);
}

// -------------------------- 写寄存器（含银行切换） --------------------------
void ICM45686_SPI_WriteReg(uint8_t bank, uint8_t reg_addr, uint8_t data) {
    ICM45686_SetRegBank(bank);  // 切换到目标银行
    ICM45686_CS_LOW();
    Delay_us(5);

    // 发送寄存器地址（写标志：bit7=0）
    ICM45686_SPI_ReadWriteByte(reg_addr & 0x7F);
    // 发送数据
    ICM45686_SPI_ReadWriteByte(data);

    Delay_us(5);
    ICM45686_CS_HIGH();
}

// -------------------------- 读寄存器（含银行切换） --------------------------
uint8_t ICM45686_SPI_ReadReg(uint8_t bank, uint8_t reg_addr) {
    uint8_t rx_data;
    ICM45686_SetRegBank(bank);  // 切换到目标银行
    ICM45686_CS_LOW();
    Delay_us(5);

    // 发送寄存器地址（读标志：bit7=1）
    ICM45686_SPI_ReadWriteByte(reg_addr | 0x80);
    // 读取数据（发送NOP=0xFF触发接收）
    rx_data = ICM45686_SPI_ReadWriteByte(0xFF);

    Delay_us(5);
    ICM45686_CS_HIGH();
    return rx_data;
}

// -------------------------- 初始化（修正唤醒流程，基于文档5.2/5.3） --------------------------
uint8_t ICM45686_SPI_Init(void) {
    uint8_t device_id;

    // 1. 上电延时（确保电源稳定，文档5.1要求至少100ms，延长到500ms）
    Delay_ms(500);

    // 2. 初始化SPI2
    ICM45686_SPI2_Init();

    // 3. 切换到User Bank 0（显式确认，避免默认银行异常）
    ICM45686_SetRegBank(ICM45686_BANK_0);

    // 4. 读取WHO_AM_I（验证设备连接，默认值0x47）
    device_id = ICM45686_SPI_ReadReg(ICM45686_BANK_0, ICM45686_WHO_AM_I);
    if (device_id != 0x47) {
        return ICM45686_ERROR;  // ID错误返回失败
    }

    // 5. 唤醒设备（配置PWR_MGMT0，文档5.2/5.3）
    // bit3-2=11（GYRO_MODE=低噪声模式），bit1-0=11（ACCEL_MODE=低噪声模式）
    ICM45686_SPI_WriteReg(ICM45686_BANK_0, ICM45686_PWR_MGMT0, 0x0F);
    Delay_ms(200);  // 等待振荡器稳定（文档要求至少100ms，延长到200ms）

    // 6. 配置量程（对齐MPU9250默认：gyro±2000dps，accel±2g）
    // GYRO_CONFIG0：量程0x00（2000dps） + ODR 0x08（100Hz）
    ICM45686_SPI_WriteReg(ICM45686_BANK_0, ICM45686_GYRO_CONFIG0, ICM45686_GYRO_2000DPS | ICM45686_ODR_100HZ);
    // ACCEL_CONFIG0：量程0x03（2g） + ODR 0x08（100Hz）
    ICM45686_SPI_WriteReg(ICM45686_BANK_0, ICM45686_ACCEL_CONFIG0, ICM45686_ACC_2G | ICM45686_ODR_100HZ);

    // 7. 配置低通滤波（对齐MPU9250 98Hz效果，文档4.3.1.2）
    // GYRO_CONFIG1：bit3-2=01（2阶滤波），bit1-0=00（保留）
    ICM45686_SPI_WriteReg(ICM45686_BANK_0, ICM45686_GYRO_CONFIG1, 0x10);
    // ACCEL_CONFIG1：bit4-3=01（2阶滤波），bit2-0=00（保留）
    ICM45686_SPI_WriteReg(ICM45686_BANK_0, ICM45686_ACCEL_CONFIG1, 0x10);

    return ICM45686_OK;
}

// -------------------------- 读取原始数据（对齐MPU9250格式） --------------------------
void ICM45686_SPI_ReadRawData(int16_t *gyro, int16_t *accel) {
    uint8_t buf[12];
    uint8_t i;

    // 切换到User Bank 0（确保访问数据寄存器）
    ICM45686_SetRegBank(ICM45686_BANK_0);
    ICM45686_CS_LOW();
    Delay_us(5);

    // 发送加速度计首地址（0x1F）+读标志（0x80），连续读12字节（accel6+gyro6）
    ICM45686_SPI_ReadWriteByte(ICM45686_ACCEL_DATA_X1 | 0x80);
    for (i = 0; i < 12; i++) {
        buf[i] = ICM45686_SPI_ReadWriteByte(0xFF);
    }

    Delay_us(5);
    ICM45686_CS_HIGH();

    // 组合16位数据（高字节在前，与MPU一致）
    accel[0] = (int16_t)((buf[0] << 8) | buf[1]);  // X轴加速度
    accel[1] = (int16_t)((buf[2] << 8) | buf[3]);  // Y轴加速度
    accel[2] = (int16_t)((buf[4] << 8) | buf[5]);  // Z轴加速度
    gyro[0]  = (int16_t)((buf[6] << 8) | buf[7]);  // X轴陀螺仪
    gyro[1]  = (int16_t)((buf[8] << 8) | buf[9]);  // Y轴陀螺仪
    gyro[2]  = (int16_t)((buf[10] << 8) | buf[11]);// Z轴陀螺仪
}