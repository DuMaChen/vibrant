#include "icm45686.h"
#include "spi.h"
#include "inv_imu.h"
#include "inv_imu_driver.h"
#include "inv_imu_defs.h"
#include "stm32f10x_spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "delay.h"
#include <stdio.h>

// SPI读寄存器函数（适配ICM45686）
static int spi_read_reg(uint8_t reg, uint8_t *buf, uint32_t len) {
    uint8_t cmd = reg | 0x80;  // 读命令（最高位为1）
    
    ICM45686_CS_LOW();  // 拉低ICM45686片选
    SPI2_ReadWriteByte(cmd);  // 发送读命令和寄存器地址
    
    for (uint32_t i = 0; i < len; i++) {
        buf[i] = SPI2_ReadWriteByte(0xFF);  // 读取数据
    }
    
    ICM45686_CS_HIGH();  // 拉高片选
    return 0;
}

// SPI写寄存器函数（适配ICM45686）
static int spi_write_reg(uint8_t reg, const uint8_t *buf, uint32_t len) {
    uint8_t cmd = reg & 0x7F;  // 写命令（最高位为0）
    
    ICM45686_CS_LOW();  // 拉低片选
    SPI2_ReadWriteByte(cmd);  // 发送写命令和寄存器地址
    
    for (uint32_t i = 0; i < len; i++) {
        SPI2_ReadWriteByte(buf[i]);  // 写入数据
    }
    
    ICM45686_CS_HIGH();  // 拉高片选
    return 0;
}

inv_imu_error_t ICM45686_SPI_Init(void) {
    uint8_t who_am_i;
    int ret;

    // 初始化SPI2（与Si24R1共用SPI2，通过片选区分）
    SPI2_Init();
    SPI2_SetSpeed(SPI_BaudRatePrescaler_16);  // 设置合适的SPI速度

    // 初始化传感器设备结构体
    memset(&icm45686_dev, 0, sizeof(inv_imu_device_t));
    icm45686_dev.transport.serif_type = UI_SPI;  // 设置为SPI通信
    icm45686_dev.transport.read_reg = spi_read_reg;  // 绑定SPI读函数
    icm45686_dev.transport.write_reg = spi_write_reg;  // 绑定SPI写函数
    icm45686_dev.transport.sleep_us = delay_us;  // 绑定延时函数

    // 检查设备ID
    ret = inv_imu_get_who_am_i(&icm45686_dev, &who_am_i);
    if (ret != INV_IMU_OK || who_am_i != ICM45686_WHO_AM_I) {
        return ICM45686_ERROR;
    }

    // 传感器软复位
    inv_imu_soft_reset(&icm45686_dev);
    delay_ms(100);

    // 配置传感器工作模式
    inv_imu_set_accel_mode(&icm45686_dev, ACCEL_MODE_NORMAL);  // 加速度计正常模式
    inv_imu_set_gyro_mode(&icm45686_dev, GYRO_MODE_NORMAL);    // 陀螺仪正常模式
    inv_imu_set_accel_frequency(&icm45686_dev, ACCEL_ODR_1000HZ);  // 加速度计采样率
    inv_imu_set_gyro_frequency(&icm45686_dev, GYRO_ODR_1000HZ);    // 陀螺仪采样率

    // 配置FIFO（如果需要）
    inv_imu_fifo_config_t fifo_cfg = {
        .fifo_mode = FIFO_CONFIG0_FIFO_MODE_STREAM,
        .fifo_depth = FIFO_CONFIG0_FIFO_DEPTH_MAX,
        .fifo_wm_th = 100,
        .accel_en = 1,
        .gyro_en = 1
    };
    inv_imu_set_fifo_config(&icm45686_dev, &fifo_cfg);

    return ICM45686_OK;
}