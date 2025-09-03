#ifndef _MPU9250_DRIVER_H
#define _MPU9250_DRIVER_H

#include <stdint.h>
#include "stm32f10x.h"
#include "mpu9250_typedef.h"

// ???????
#define MPU9250_OK     0
#define MPU9250_ERROR  1

// -------------------------- 引脚定义 --------------------------
#define MPU9250_CS_PORT    GPIOB
#define MPU9250_CS_PIN     GPIO_Pin_12
#define MPU9250_CS_HIGH()  GPIO_SetBits(MPU9250_CS_PORT, MPU9250_CS_PIN)
#define MPU9250_CS_LOW()   GPIO_ResetBits(MPU9250_CS_PORT, MPU9250_CS_PIN)

// -------------------------- MPU9250寄存器地址 --------------------------
#define MPU9250_WHO_AM_I   0x75    // 设备ID寄存器（默认值0x71）
#define MPU9250_PWR_MGMT_1 0x6B    // 电源管理寄存器1（默认睡眠模式0x40）
#define MPU9250_GYRO_CFG   0x1B    // 陀螺仪量程配置寄存器
#define MPU9250_ACC_CFG    0x1C    // 加速度计量程配置寄存器
#define MPU9250_CONFIG     0x1A    // 低通滤波配置寄存器
#define MPU9250_SMPLRT_DIV 0x19    // 采样率分频寄存器

// 陀螺仪/加速度计量程选项
#define MPU9250_GYRO_250DPS  0x00  // ±250°/s
#define MPU9250_GYRO_500DPS  0x08  // ±500°/s
#define MPU9250_GYRO_1000DPS 0x10  // ±1000°/s
#define MPU9250_GYRO_2000DPS 0x18  // ±2000°/s
#define MPU9250_ACC_2G       0x00  // ±2g
#define MPU9250_ACC_4G       0x08  // ±4g
#define MPU9250_ACC_8G       0x10  // ±8g
#define MPU9250_ACC_16G      0x18  // ±16g

// -------------------------- 函数声明 --------------------------
// SPI2初始化（MPU9250专用）
void MPU9250_SPI2_Init(void);
// SPI单字节读写（底层）
uint8_t MPU9250_SPI_ReadWriteByte(uint8_t tx_data);
// MPU9250写寄存器（SPI）
void MPU9250_SPI_WriteReg(uint8_t reg_addr, uint8_t data);
// MPU9250读寄存器（SPI）
uint8_t MPU9250_SPI_ReadReg(uint8_t reg_addr);
// MPU9250初始化（SPI模式，返回0成功，1失败）
uint8_t MPU9250_SPI_Init(void);
// 读取MPU9250原始数据（陀螺仪+加速度计）
void MPU9250_SPI_ReadRawData(int16_t *gyro, int16_t *accel);

#endif