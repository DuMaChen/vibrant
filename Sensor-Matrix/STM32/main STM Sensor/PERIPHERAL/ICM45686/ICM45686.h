#ifndef _ICM45686_DRIVER_H
#define _ICM45686_DRIVER_H
#include <stdint.h>
#include "stm32f10x.h"
#include "mpu9250_typedef.h"

// 状态定义（对齐MPU9250）
#define ICM45686_OK     0
#define ICM45686_ERROR  1

// -------------------------- 引脚定义（复用MPU9250 SPI2引脚） --------------------------
#define ICM45686_CS_PORT    GPIOB
#define ICM45686_CS_PIN     GPIO_Pin_12
#define ICM45686_CS_HIGH()  GPIO_SetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)
#define ICM45686_CS_LOW()   GPIO_ResetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)

// -------------------------- ICM45686关键寄存器地址（基于AN-000478文档修正） --------------------------
#define ICM45686_REG_BANK_SEL 0x76    // 寄存器银行选择（User Bank 0默认）
#define ICM45686_WHO_AM_I     0x75    // 设备ID寄存器（User Bank 0，默认值0x47）
#define ICM45686_PWR_MGMT0    0x10    // 电源管理0（User Bank 0，控制 gyro/accel 唤醒）
#define ICM45686_GYRO_CONFIG0 0x4F    // 陀螺仪量程+ODR（User Bank 0）
#define ICM45686_ACCEL_CONFIG0 0x1B   // 加速度计量程+ODR（User Bank 0）
#define ICM45686_GYRO_CONFIG1 0x51    // 陀螺仪滤波（User Bank 0）
#define ICM45686_ACCEL_CONFIG1 0x53   // 加速度计滤波（User Bank 0）
#define ICM45686_ACCEL_DATA_X1 0x1F   // 加速度计X轴高位数据（User Bank 0，原始数据起始）

// -------------------------- 寄存器银行选择宏（基于文档4.5.9） --------------------------
#define ICM45686_BANK_0 0x00  // User Bank 0（默认）
#define ICM45686_BANK_1 0x01  // User Bank 1
#define ICM45686_BANK_2 0x02  // User Bank 2
#define ICM45686_BANK_4 0x04  // User Bank 4

// -------------------------- 量程配置宏（基于文档4.3.1.2修正） --------------------------
// 陀螺仪量程（GYRO_CONFIG0[7:5]：GYRO_FS_SEL）
#define ICM45686_GYRO_250DPS  0x60  // ±250°/s（011）
#define ICM45686_GYRO_500DPS  0x40  // ±500°/s（010）
#define ICM45686_GYRO_1000DPS 0x20  // ±1000°/s（001）
#define ICM45686_GYRO_2000DPS 0x00  // ±2000°/s（000，默认）

// 加速度计量程（ACCEL_CONFIG0[7:5]：ACCEL_FS_SEL）
#define ICM45686_ACC_2G       0x03  // ±2g（011，默认）
#define ICM45686_ACC_4G       0x02  // ±4g（010）
#define ICM45686_ACC_8G       0x01  // ±8g（001）
#define ICM45686_ACC_16G      0x00  // ±16g（000）

// 输出速率配置（GYRO_CONFIG0[3:0]/ACCEL_CONFIG0[3:0]：ODR）
#define ICM45686_ODR_100HZ    0x08  // 100Hz（1000）
#define ICM45686_ODR_200HZ    0x07  // 200Hz（0111）
#define ICM45686_ODR_1000HZ   0x06  // 1000Hz（0110）

// -------------------------- 函数声明（1:1对齐MPU9250函数） --------------------------
// 切换寄存器银行（必须先切换再访问对应寄存器）
void ICM45686_SetRegBank(uint8_t bank);
// SPI2初始化（ICM45686专用，适配IO驱动特性）
void ICM45686_SPI2_Init(void);
// SPI单字节读写（底层函数，优化时序）
uint8_t ICM45686_SPI_ReadWriteByte(uint8_t tx_data);
// ICM45686写寄存器（含银行切换）
void ICM45686_SPI_WriteReg(uint8_t bank, uint8_t reg_addr, uint8_t data);
// ICM45686读寄存器（含银行切换）
uint8_t ICM45686_SPI_ReadReg(uint8_t bank, uint8_t reg_addr);
// ICM45686初始化（SPI模式，修正唤醒流程）
uint8_t ICM45686_SPI_Init(void);
// 读取ICM45686原始数据（对齐MPU9250数据格式）
void ICM45686_SPI_ReadRawData(int16_t *gyro, int16_t *accel);

#endif