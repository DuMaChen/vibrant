#ifndef _ICM45686_DRIVER_H
#define _ICM45686_DRIVER_H
#include <stdint.h>
#include "stm32f10x.h"

// ICM45686片选引脚定义
#define ICM45686_CS_PORT GPIOA
#define ICM45686_CS_PIN GPIO_Pin_3
#define ICM45686_CS_LOW() GPIO_ResetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)
#define ICM45686_CS_HIGH() GPIO_SetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)

// 传感器ID和转换系数
#define ICM45686_WHO_AM_I 0x68
#define ACCEL_SCALE 0.000598f  // 假设满量程±16g，转换系数=16*2/65536
#define GYRO_SCALE 0.001065f   // 假设满量程±2000dps，转换系数=2000*2/65536

#endif