/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 2.2.1, 260422
	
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
#define ACCEL_SCALE (4000.0f / 32767.0f)  // ≈ 0.12208，单位 mg/LSB
                                           // 与GetRawData输出单位(mg)一致
#define GYRO_SCALE  (1000.0f / 32767.0f)  // ≈ 0.03052，单位 dps/LSB
                                           // 与GetRawData输出单位(dps)一致，
                                           // 并充分利用int16_t精度

#define ICM45686_OK 0
#define ICM45686_ERROR -1

// 校准模块配置
#define ICM_CALIB_WARMUP_MS       2000   // Mahony收敛等待时间(ms)
#define ICM_CALIB_SAMPLE_COUNT    60     // 稳定后采集帧数
#define ICM_CALIB_SAMPLE_INTERVAL_MS 10 // 采样间隔(ms)，对应100Hz
#define ICM_CALIB_JITTER_COS      0.97f // 抖动容忍阈值

// 校准状态
typedef enum {
    ICM_CALIB_IDLE     = 0,
    ICM_CALIB_WARMUP,       // 等待Mahony收敛
    ICM_CALIB_SAMPLING,     // 球面均值采样中
    ICM_CALIB_DONE,         // 采样完成，结果可读
    ICM_CALIB_FAILED        // 抖动超阈值，校准失败
} ICM_CalibState_t;

// 校准结果
typedef struct {
    float    q[4];     // w, x, y, z（归一化浮点，供上层直接使用）
    int16_t  q_i16[4]; // 同上，Q15编码，供Payload_IMU_t打包
    uint8_t  valid;
} ICM_CalibResult_t;

uint8_t ICM45686_Init(int use_ln, int accel_en, int gyro_en);
int ICM45686_GetRawData(float accel_mg[3], float gyro_dps[3], float *temp_degc);

static float invSqrt(float x);

void ICM45686_CalibrateGyro(float gyro[3]);
void ICM45686_GetAHRSFeatures(int16_t *quat_out, int16_t *lin_acc_out, int16_t *raw_acc, int16_t *raw_gyro);
void ICM45686_GetRawCache(float *cache);

void ICM45686_EnterShutdown(void);
void ICM45686_EnterLowPower(void);
void ICM45686_EnterNormalMode(void);

void ICM45686_CalibStart(void);
void ICM45686_CalibTick(void);
ICM_CalibState_t ICM45686_CalibGetState(void);
uint8_t ICM45686_CalibIsDone(void);
uint8_t ICM45686_CalibIsFailed(void);
const ICM_CalibResult_t* ICM45686_CalibGetRef(void);
void ICM45686_CalibReset(void);

static int icm45686_write_regs(uint8_t reg, const uint8_t *buf, uint32_t len);
static int icm45686_read_regs(uint8_t reg, uint8_t *buf, uint32_t len);

#endif