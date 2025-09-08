#ifndef _ICM45686_DRIVER_H
#define _ICM45686_DRIVER_H
#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_spi.h"

#include "inv_imu.h"
#include "inv_imu_defs.h"
#include "inv_imu_driver.h"

#include "gpio.h"

#define ICM_USE_HARD_SPI 1

// ICM45686片选引脚定义
#define ICM45686_CS_PORT GPIOA
#define ICM45686_CS_PIN GPIO_Pin_2
#define ICM45686_CS_LOW() GPIO_ResetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)
#define ICM45686_CS_HIGH() GPIO_SetBits(ICM45686_CS_PORT, ICM45686_CS_PIN)

// 传感器ID和转换系数
#define ICM45686_WHO_AM_I 0xE9
#define ACCEL_SCALE 0.000598f // 假设满量程±16g，转换系数=16*2/65536
#define GYRO_SCALE 0.001065f  // 假设满量程±2000dps，转换系数=2000*2/65536

#define ICM45686_OK 0
#define ICM45686_ERROR -1

#define SPI_IMU_CS PAout(2) // 选中IMU

#define INV_MSG(level, msg, ...)                                               \
  printf("%d," msg "\r\n", __LINE__, ##__VA_ARGS__)

#define SI_CHECK_RC(rc)                                                        \
  do {                                                                         \
    if (si_print_error_if_any(rc)) {                                           \
      INV_MSG(INV_MSG_LEVEL_ERROR, "At %s (line %d)", __FILE__, __LINE__);     \
      delay_ms(100);                                                           \
      return rc;                                                               \
    }                                                                          \
  } while (0)

static inv_imu_device_t icm45686_dev;

int si_print_error_if_any(int rc);
uint8_t IMU_init(void);
int ICM45686_GetRawData(float accel_mg[3],
                                               float gyro_dps[3],
                                               float *temp_degc);

static float invSqrt(float x);
static void calGyroVariance(float data[], int length, float sqrResult[],
                            float avgResult[]);
void ICM45686_CalibrateGyro(void);
static void IMU_AHRSupdate(float gx, float gy, float gz, float ax, float ay,
                           float az);

void ICM45686_GetYawPitchRoll(float *ypr);
void ICM45686_GetRawCache(float *cache);

static int icm45686_write_regs(uint8_t reg, const uint8_t *buf, uint32_t len);
static int icm45686_read_regs(uint8_t reg, uint8_t *buf, uint32_t len);
static uint8_t io_write_reg(uint8_t reg, uint8_t value);

#endif