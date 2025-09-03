#ifndef _ICM45686_DRIVER_H
#define _ICM45686_DRIVER_H
#include <stdint.h>
#include "stm32f10x.h"

// ICM45686片选引脚定义
#define ICM45686_CS_PORT GPIOA
<<<<<<< HEAD
#define ICM45686_CS_PIN GPIO_Pin_2
=======
#define ICM45686_CS_PIN GPIO_Pin_3
>>>>>>> 05362d2 (feat:进一步改用)
#define ICM45686_CS_LOW() GPIO_ResetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)
#define ICM45686_CS_HIGH() GPIO_SetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)

// 传感器ID和转换系数
#define ICM45686_WHO_AM_I 0x68
#define ACCEL_SCALE 0.000598f  // 假设满量程±16g，转换系数=16*2/65536
#define GYRO_SCALE 0.001065f   // 假设满量程±2000dps，转换系数=2000*2/65536
<<<<<<< HEAD

#define ICM45686_OK 0
#define ICM45686_ERROR 1

#define M_PI  (float)3.1415926535
typedef struct
{
    float x;
    float y;
    float z;
} xyz_f_t;
extern xyz_f_t north,west;

// 内部函数声明
static int icm45686_read_regs(uint8_t reg, uint8_t* buf, uint32_t len);
static int icm45686_write_regs(uint8_t reg, const uint8_t* buf, uint32_t len);
static float invSqrt(float x);
static void calGyroVariance(float data[], int length, float sqrResult[], float avgResult[]);

uint8_t ICM45686_Init(int use_ln, int accel_en, int gyro_en);
int ICM45686_GetRawData(float accel_mg[3], float gyro_dps[3], float *temp_degc);
void ICM45686_CalibrateGyro(void);
void ICM45686_GetYawPitchRoll(float *ypr);
void ICM45686_GetRawCache(float *cache);
=======
>>>>>>> 05362d2 (feat:进一步改用)

#endif