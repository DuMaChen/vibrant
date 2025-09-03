#include "mpu9250.h"
#include "stm32f10x_spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "delay.h"
#include <stdio.h>


// -------------------------- SPI2初始化（MPU9250专用） --------------------------
void MPU9250_SPI2_Init(void) {
    GPIO_InitTypeDef GPIO_InitStruct;
    SPI_InitTypeDef SPI_InitStruct;

    // 1. 使能时钟（SPI2+GPIOB）
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);  // SPI2在APB1（36MHz）
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE); // PB12~PB15时钟

    // 2. 配置SPI2引脚（SCK=PB13, MISO=PB14, MOSI=PB15）
    // SCK/MOSI：推挽复用输出；MISO：浮空输入（或上拉输入）
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_13 | GPIO_Pin_15;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF_PP;          // 复用推挽（SPI外设控制）
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStruct);

    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_14;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_IN_FLOATING;    // MISO浮空输入（SPI标准）
    GPIO_Init(GPIOB, &GPIO_InitStruct);

    // 3. 配置CS引脚（PB12，推挽输出）
    GPIO_InitStruct.GPIO_Pin = GPIO_Pin_12;
    GPIO_InitStruct.GPIO_Mode = GPIO_Mode_Out_PP;         // 普通推挽输出
    GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStruct);
    MPU9250_CS_HIGH(); // 初始片选拉高（未选中）

    // 4. 配置SPI2参数（匹配MPU9250 SPI协议）
    SPI_InitStruct.SPI_Direction = SPI_Direction_2Lines_FullDuplex; // 全双工
    SPI_InitStruct.SPI_Mode = SPI_Mode_Master;                     // 主机模式
    SPI_InitStruct.SPI_DataSize = SPI_DataSize_8b;                 // 8位数据
    SPI_InitStruct.SPI_CPOL = SPI_CPOL_Low;                        // 时钟空闲电平低（模式0）
    SPI_InitStruct.SPI_CPHA = SPI_CPHA_1Edge;                     // 第一个边沿采样（模式0），MPU9250仅支持模式0
    SPI_InitStruct.SPI_NSS = SPI_NSS_Soft;                        // 软件片选（不用硬件NSS）
    // SPI速率：APB1=36MHz，分频系数8→4.5MHz（MPU9250最大支持10MHz，留有余量）
    SPI_InitStruct.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_8;
    SPI_InitStruct.SPI_FirstBit = SPI_FirstBit_MSB;                // 高位先行（MPU9250要求）
    SPI_InitStruct.SPI_CRCPolynomial = 7;                         // CRC多项式（默认7）
    SPI_Init(SPI2, &SPI_InitStruct);

    // 5. 使能SPI2
    SPI_Cmd(SPI2, ENABLE);
}

// -------------------------- SPI单字节读写（底层） --------------------------
// 功能：发送1字节数据，同时接收1字节数据（SPI全双工特性）
uint8_t MPU9250_SPI_ReadWriteByte(uint8_t tx_data) {
    // 等待发送缓冲区空
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET);
    // 发送数据
    SPI_I2S_SendData(SPI2, tx_data);
    // 等待接收缓冲区非空
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_RXNE) == RESET);
    // 返回接收数据
    return SPI_I2S_ReceiveData(SPI2);
}

// -------------------------- MPU9250写寄存器（SPI） --------------------------
// 原理：MPU9250 SPI写操作→地址最高位为0（写标志），先发送地址，再发送数据
void MPU9250_SPI_WriteReg(uint8_t reg_addr, uint8_t data) {
    MPU9250_CS_LOW();          // 片选拉低（选中MPU9250）
    Delay_us(1);               // 稳定片选信号（微秒级延时）
    
    // 发送寄存器地址（写标志：bit7=0）
    MPU9250_SPI_ReadWriteByte(reg_addr & 0x7F); 
    // 发送要写入的数据
    MPU9250_SPI_ReadWriteByte(data);
    
    Delay_us(1);
    MPU9250_CS_HIGH();         // 片选拉高（释放）
}

// -------------------------- MPU9250读寄存器（SPI） --------------------------
// 原理：MPU9250 SPI读操作→地址最高位为1（读标志），先发送地址，再读取数据
uint8_t MPU9250_SPI_ReadReg(uint8_t reg_addr) {
    uint8_t rx_data;
    
    MPU9250_CS_LOW();          // 片选拉低（选中）
    Delay_us(1);
    
    // 发送寄存器地址（读标志：bit7=1）
    MPU9250_SPI_ReadWriteByte(reg_addr | 0x80); 
    // 读取寄存器数据（发送NOP=0xFF触发接收）
    rx_data = MPU9250_SPI_ReadWriteByte(0xFF);
    
    Delay_us(1);
    MPU9250_CS_HIGH();         // 片选拉高（释放）
    
    return rx_data;
}

// -------------------------- MPU9250初始化（SPI模式） --------------------------
uint8_t MPU9250_SPI_Init(void) {
    uint8_t device_id;
    
    // 1. 上电延时（确保MPU9250电源稳定）
    Delay_ms(500);
    
    // 2. 初始化SPI2和CS引脚
    MPU9250_SPI2_Init();
    
    // 3. 读取WHO_AM_I寄存器，验证设备连接
    device_id = MPU9250_SPI_ReadReg(MPU9250_WHO_AM_I);
    if (device_id != 0x70) {   // MPU9250默认ID为0x71，0x70是假的MPU6500
        return 1; // 设备未连接或SPI通信失败
    }
    
    // 4. 唤醒MPU9250（默认处于睡眠模式，PWR_MGMT_1=0x40）
    MPU9250_SPI_WriteReg(MPU9250_PWR_MGMT_1, 0x00); // 唤醒，使用内部8MHz振荡器
    Delay_ms(100); // 等待振荡器稳定
    
    // 5. 配置默认量程（可根据需求修改）
    MPU9250_SPI_WriteReg(MPU9250_GYRO_CFG, MPU9250_GYRO_250DPS); // 陀螺仪±250°/s
    MPU9250_SPI_WriteReg(MPU9250_ACC_CFG, MPU9250_ACC_2G);        // 加速度计±2g
    MPU9250_SPI_WriteReg(MPU9250_CONFIG, 0x03);                   // 低通滤波98Hz（减少噪声）
    MPU9250_SPI_WriteReg(MPU9250_SMPLRT_DIV, 9);                  // 采样率=100Hz（1000/(1+9)）
    
    return 0; // 初始化成功
}

// -------------------------- 读取MPU9250原始数据 --------------------------
// 功能：读取陀螺仪（3轴）和加速度计（3轴）原始数据，存储到数组
// 参数：gyro[3] = {X, Y, Z}，accel[3] = {X, Y, Z}（16位有符号整数）
void MPU9250_SPI_ReadRawData(int16_t *gyro, int16_t *accel) {
    uint8_t buf[12]; // 存储12字节原始数据（ accel[6字节] + gyro[6字节] ）
    uint8_t i;
    
    MPU9250_CS_LOW();
    Delay_us(1);
    
    // 1. 发送加速度计首地址（0x3B）+读标志（0x80），连续读取12字节
    MPU9250_SPI_ReadWriteByte(0x3B | 0x80); 
    for (i = 0; i < 12; i++) {
        buf[i] = MPU9250_SPI_ReadWriteByte(0xFF); // 连续读取数据
    }
    
    Delay_us(1);
    MPU9250_CS_HIGH();
    
    // 2. 组合16位数据（MPU9250数据格式：高字节在前，低字节在后）
    accel[0] = (int16_t)((buf[0] << 8) | buf[1]); // 加速度计X
    accel[1] = (int16_t)((buf[2] << 8) | buf[3]); // 加速度计Y
    accel[2] = (int16_t)((buf[4] << 8) | buf[5]); // 加速度计Z
    gyro[0]  = (int16_t)((buf[6] << 8) | buf[7]); // 陀螺仪X
    gyro[1]  = (int16_t)((buf[8] << 8) | buf[9]); // 陀螺仪Y
    gyro[2]  = (int16_t)((buf[10] << 8) | buf[11]);// 陀螺仪Z
}