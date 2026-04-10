/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 2.0.0, 260407
	
	ICM45686.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef _ICM45686_DRIVER_H
#define _ICM45686_DRIVER_H
#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_spi.h"
#include <stdint.h>

// ICM45686片选引脚定义
#define ICM45686_CS_PORT GPIOA
#define ICM45686_CS_PIN GPIO_Pin_2
#define ICM45686_CS_LOW() GPIO_ResetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)
#define ICM45686_CS_HIGH() GPIO_SetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)

// 传感器ID和转换系数
#define ICM45686_WHO_AM_I 0x68
#define ACCEL_SCALE 0.000488f // 假设满量程±16g，转换系数=16*2/65536
#define GYRO_SCALE 0.0610f  // 假设满量程±2000dps，转换系数=2000*2/65536

#define ICM45686_OK 0
#define ICM45686_ERROR -1

uint8_t ICM45686_Init(int use_ln, int accel_en, int gyro_en);
int ICM45686_GetRawData(float accel_mg[3], float gyro_dps[3], float *temp_degc);

static float invSqrt(float x);
//static void calGyroVariance(float data[], int length, float sqrResult[],
//                            float avgResult[]);
//void ICM45686_CalibrateGyro(void);
void ICM45686_CalibrateGyro(float gyro[3]);
void ICM45686_GetAHRSFeatures(int16_t *quat_out, int16_t *lin_acc_out, int16_t *raw_acc, int16_t *raw_gyro);

//void ICM45686_GetYawPitchRoll(float *ypr);
void ICM45686_GetRawCache(float *cache);

void ICM45686_EnterShutdown(void);
void ICM45686_EnterLowPower(void);
void ICM45686_EnterNormalMode(void);

static int icm45686_write_regs(uint8_t reg, const uint8_t *buf, uint32_t len);
static int icm45686_read_regs(uint8_t reg, uint8_t *buf, uint32_t len);

#endif