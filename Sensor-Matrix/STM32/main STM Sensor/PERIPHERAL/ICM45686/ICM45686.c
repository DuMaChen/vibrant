<<<<<<< HEAD
#include "ICM45686.h"
#include "delay.h"
#include "inv_imu.h"
#include "inv_imu_defs.h"
#include "inv_imu_driver.h"
#include "math.h"
#include "spi.h"
=======
#include "icm45686.h"
#include "spi.h"
#include "inv_imu.h"
#include "inv_imu_driver.h"
#include "inv_imu_defs.h"
#include "stm32f10x_spi.h"
>>>>>>> 05362d2 (feat:进一步改用)
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_spi.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>

<<<<<<< HEAD
// 设备结构体（全局唯一）
static inv_imu_device_t icm45686_dev;

// 姿态解算相关全局变量
static volatile float exInt, eyInt, ezInt;                        // 误差积分
static volatile float q0 = 1.0f, q1 = 0.0f, q2 = 0.0f, q3 = 0.0f; // 四元数
static volatile uint32_t lastUpdate, now;                         // 时间戳
static float gyro_offset[3] = {0};                                // 陀螺仪零偏
xyz_f_t north, west;                                              // 方向向量
static float TTangles_gyro[7]; // 传感器原始数据缓存

/************************** SPI读写函数 **************************/
static int icm45686_read_regs(uint8_t reg, uint8_t *buf, uint32_t len) {
  uint8_t cmd = reg | 0x80; // 读命令（最高位为1）

  ICM45686_CS_LOW();
  if (SPI2_ReadWriteByte(cmd) == 0xFF) { // 检查发送命令是否超时
    ICM45686_CS_HIGH();
    return -1;
  } else {
    for (uint32_t i = 0; i < len; i++) {
      buf[i] = SPI2_ReadWriteByte(0xFF);
      if (buf[i] == 0xFF && i == 0) {
        ICM45686_CS_HIGH();
        return -1; // 首字节超时即判定失败
      }
    }
  }
  ICM45686_CS_HIGH();
  return 0;
}

static int icm45686_write_regs(uint8_t reg, const uint8_t *buf, uint32_t len) {
  uint8_t cmd = reg & 0x7F; // 写命令（最高位为0）

  ICM45686_CS_LOW();
  SPI2_ReadWriteByte(cmd); // 发送寄存器地址
  for (uint32_t i = 0; i < len; i++) {
    SPI2_ReadWriteByte(buf[i]); // 写入数据
  }
  ICM45686_CS_HIGH();
  return 0;
}

/************************** 设备初始化 **************************/
// 基础初始化（硬件配置、通信层初始化）
static int icm45686_hw_init(void) {
  // 初始化SPI2
  SPI2_Init();
  SPI2_SetSpeed(SPI_BaudRatePrescaler_16); // 配置SPI速度

  // 初始化片选引脚
  GPIO_InitTypeDef GPIO_InitStructure;
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
  GPIO_InitStructure.GPIO_Pin = ICM45686_CS_PIN;
  GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
  GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(ICM45686_CS_PORT, &GPIO_InitStructure);
  ICM45686_CS_HIGH(); // 初始拉高片选

  // 初始化设备结构体
  memset(&icm45686_dev, 0, sizeof(inv_imu_device_t));
  icm45686_dev.transport.serif_type = UI_SPI4; // 4线SPI模式
  icm45686_dev.transport.read_reg = icm45686_read_regs;
  icm45686_dev.transport.write_reg = icm45686_write_regs;
  icm45686_dev.transport.sleep_us = delay_us;

  // 等待设备上电稳定
  delay_ms(30);
  return 0;
}

// 传感器配置初始化（工作模式、采样率等）
uint8_t ICM45686_Init(int use_ln, int accel_en, int gyro_en) {
  int rc = 0;
  uint8_t whoami;
  inv_imu_int_pin_config_t int_pin_config;
  inv_imu_int_state_t int_config;

  // 硬件层初始化
  rc = icm45686_hw_init();
  if (rc != 0) {
    printf("硬件初始化失败\r\n");
    return ICM45686_ERROR;
  }

  delay_ms(200);
  // 检查WHOAMI
  rc = inv_imu_get_who_am_i(&icm45686_dev, &whoami);
  if (rc != 0 || whoami != ICM45686_WHO_AM_I) {
    // printf("WHOAMI错误: 读到0x%02x, 预期0x%02x\r\n", whoami,
    // ICM45686_WHO_AM_I); return ICM45686_ERROR;
  }

  // 软复位
  rc = inv_imu_soft_reset(&icm45686_dev);
  delay_ms(200); // 等待复位完成
  if (rc != 0)
    return ICM45686_ERROR;

  // 配置中断引脚（高电平、脉冲模式、推挽输出）
  int_pin_config.int_polarity = INTX_CONFIG2_INTX_POLARITY_HIGH;
  int_pin_config.int_mode = INTX_CONFIG2_INTX_MODE_PULSE;
  int_pin_config.int_drive = INTX_CONFIG2_INTX_DRIVE_PP;
  rc = inv_imu_set_pin_config_int(&icm45686_dev, INV_IMU_INT1, &int_pin_config);
  if (rc != 0)
    return ICM45686_ERROR;

  // 使能数据就绪中断
  memset(&int_config, INV_IMU_DISABLE, sizeof(int_config));
  int_config.INV_UI_DRDY = INV_IMU_ENABLE;
  rc = inv_imu_set_config_int(&icm45686_dev, INV_IMU_INT1, &int_config);
  if (rc != 0)
    return ICM45686_ERROR;

  // 配置量程和采样率
  rc |= inv_imu_set_accel_fsr(&icm45686_dev,
                              ACCEL_CONFIG0_ACCEL_UI_FS_SEL_4_G); // ±4g
  rc |= inv_imu_set_gyro_fsr(&icm45686_dev,
                             GYRO_CONFIG0_GYRO_UI_FS_SEL_1000_DPS); // ±1000dps
  rc |= inv_imu_set_accel_frequency(&icm45686_dev,
                                    ACCEL_CONFIG0_ACCEL_ODR_200_HZ); // 200Hz
  rc |= inv_imu_set_gyro_frequency(&icm45686_dev,
                                   GYRO_CONFIG0_GYRO_ODR_200_HZ); // 200Hz
  if (rc != 0)
    return ICM45686_ERROR;

  // 配置带宽和电源模式
  rc |= inv_imu_set_accel_ln_bw(&icm45686_dev,
                                IPREG_SYS2_REG_131_ACCEL_UI_LPFBW_DIV_4);
  rc |= inv_imu_set_gyro_ln_bw(&icm45686_dev,
                               IPREG_SYS1_REG_172_GYRO_UI_LPFBW_DIV_4);
  rc |= inv_imu_select_accel_lp_clk(&icm45686_dev,
                                    SMC_CONTROL_0_ACCEL_LP_CLK_RCOSC);

  // 设置工作模式（低噪声/低功耗）
  if (use_ln) {
    if (accel_en)
      rc |= inv_imu_set_accel_mode(&icm45686_dev, PWR_MGMT0_ACCEL_MODE_LN);
    if (gyro_en)
      rc |= inv_imu_set_gyro_mode(&icm45686_dev, PWR_MGMT0_GYRO_MODE_LN);
  } else {
    if (accel_en)
      rc |= inv_imu_set_accel_mode(&icm45686_dev, PWR_MGMT0_ACCEL_MODE_LP);
    if (gyro_en)
      rc |= inv_imu_set_gyro_mode(&icm45686_dev, PWR_MGMT0_GYRO_MODE_LP);
  }
  if (rc != 0)
    return ICM45686_ERROR;

  // 初始化姿态解算变量
  exInt = eyInt = ezInt = 0.0f;
  delay_ms(150);
  lastUpdate = nowtime;

  return ICM45686_OK;
}

/************************** 数据读取与处理 **************************/
// 读取原始传感器数据
int ICM45686_GetRawData(float accel_mg[3], float gyro_dps[3],
                        float *temp_degc) {
  inv_imu_sensor_data_t d;
  int rc = inv_imu_get_register_data(&icm45686_dev, &d);
  if (rc != 0)
    return rc;

  // 转换加速度（±4g -> mg）
  accel_mg[0] = (float)(d.accel_data[0] * 4.0f) / 32.768f;
  accel_mg[1] = (float)(d.accel_data[1] * 4.0f) / 32.768f;
  accel_mg[2] = (float)(d.accel_data[2] * 4.0f) / 32.768f;

  // 转换陀螺仪（±1000dps）
  gyro_dps[0] = (float)(d.gyro_data[0] * 1000.0f) / 32768.0f;
  gyro_dps[1] = (float)(d.gyro_data[1] * 1000.0f) / 32768.0f;
  gyro_dps[2] = (float)(d.gyro_data[2] * 1000.0f) / 32768.0f;

  // 转换温度
  *temp_degc = 25.0f + (float)d.temp_data / 128.0f;

  // 缓存数据用于姿态解算
  TTangles_gyro[0] = accel_mg[0];
  TTangles_gyro[1] = accel_mg[1];
  TTangles_gyro[2] = accel_mg[2];
  TTangles_gyro[3] = gyro_dps[0];
  TTangles_gyro[4] = gyro_dps[1];
  TTangles_gyro[5] = gyro_dps[2];
  TTangles_gyro[6] = *temp_degc;

  return 0;
}

/************************** 姿态解算相关 **************************/
// 快速平方根倒数
static float invSqrt(float x) {
  float halfx = 0.5f * x;
  float y = x;
  long i = *(long *)&y;
  i = 0x5f3759df - (i >> 1);
  y = *(float *)&i;
  y = y * (1.5f - (halfx * y * y));
  return y;
}

// 计算陀螺仪方差（用于零偏校准）
static void calGyroVariance(float data[], int length, float sqrResult[],
                            float avgResult[]) {
  static double Gyro_fill[3][300] = {0};
  static double Gyro_total[3] = {0};
  static double sqrGyro_total[3] = {0};
  static int GyroinitFlag = 0;
  static int GyroCount = 0;
  double tmplen = length;

  for (int i = 0; i < 3; i++) {
    if (GyroinitFlag) {
      Gyro_total[i] -= Gyro_fill[i][GyroCount];
      sqrGyro_total[i] -= Gyro_fill[i][GyroCount] * Gyro_fill[i][GyroCount];
    }
    Gyro_fill[i][GyroCount] = data[i];
    Gyro_total[i] += data[i];
    sqrGyro_total[i] += data[i] * data[i];
  }

  GyroCount++;
  if (GyroCount >= length) {
    GyroCount = 0;
    GyroinitFlag = 1;
  }

  if (GyroinitFlag) {
    for (int i = 0; i < 3; i++) {
      avgResult[i] = (float)(Gyro_total[i] / tmplen);
      sqrResult[i] =
          (float)((sqrGyro_total[i] - Gyro_total[i] * Gyro_total[i] / tmplen) /
                  tmplen);
    }
  } else {
    for (int i = 0; i < 3; i++) {
      avgResult[i] = 0;
      sqrResult[i] = 100;
    }
  }
}

// 校准陀螺仪零偏
void ICM45686_CalibrateGyro(void) {
  float sqrResult[3], avgResult[3];
  static int CalCount = 0;
  float gyro_data[3] = {TTangles_gyro[3], TTangles_gyro[4], TTangles_gyro[5]};

  calGyroVariance(gyro_data, 100, sqrResult, avgResult);
  if (sqrResult[0] < 0.02f && sqrResult[1] < 0.02f && sqrResult[2] < 0.02f &&
      CalCount >= 99) {
    gyro_offset[0] = avgResult[0];
    gyro_offset[1] = avgResult[1];
    gyro_offset[2] = avgResult[2];
    exInt = eyInt = ezInt = 0; // 重置误差积分
    CalCount = 0;
    printf("陀螺仪校准完成\r\n");
  } else if (CalCount < 100) {
    CalCount++;
  }
}

// AHRS姿态更新（Madgwick算法）
#define Kp 0.5f   // 比例增益
#define Ki 0.001f // 积分增益
static void IMU_AHRSupdate(float gx, float gy, float gz, float ax, float ay,
                           float az) {
  float norm, halfT;
  float vx, vy, vz;
  float ex, ey, ez;
  float tempq0, tempq1, tempq2, tempq3;
  float q0q0, q0q1, q0q2, q0q3, q1q1, q1q2, q1q3, q2q2, q2q3, q3q3;

  // 计算时间间隔（微秒转秒，取半）
  now = nowtime;
  if (now < lastUpdate) {
    halfT =
        (float)(now + (0xFFFF - lastUpdate)) / 20000000.0f; // 假设定时器16位
  } else {
    halfT = (float)(now - lastUpdate) / 20000000.0f;
  }
  lastUpdate = now;

  // 加速度计数据归一化
  norm = invSqrt(ax * ax + ay * ay + az * az);
  ax *= norm;
  ay *= norm;
  az *= norm;

  // 四元数相关中间量
  q0q0 = q0 * q0;
  q0q1 = q0 * q1;
  q0q2 = q0 * q2;
  q0q3 = q0 * q3;
  q1q1 = q1 * q1;
  q1q2 = q1 * q2;
  q1q3 = q1 * q3;
  q2q2 = q2 * q2;
  q2q3 = q2 * q3;
  q3q3 = q3 * q3;

  // 估计重力方向向量
  vx = 2 * (q1q3 - q0q2);
  vy = 2 * (q0q1 + q2q3);
  vz = q0q0 - q1q1 - q2q2 + q3q3;

  // 计算方向向量（用于导航）
  north.x = 1 - 2 * (q3q3 + q2q2);
  north.y = 2 * (-q0q3 + q1q2);
  north.z = 2 * (q0q2 - q1q3);
  west.x = 2 * (q0q3 + q1q2);
  west.y = 1 - 2 * (q3q3 + q1q1);
  west.z = 2 * (-q0q1 + q2q3);

  // 计算误差（加速度计与估计重力的叉积）
  ex = ay * vz - az * vy;
  ey = az * vx - ax * vz;
  ez = ax * vy - ay * vx;

  // 误差积分
  if (ex != 0 && ey != 0 && ez != 0) {
    exInt += ex * Ki * halfT;
    eyInt += ey * Ki * halfT;
    ezInt += ez * Ki * halfT;

    // 校正陀螺仪数据
    gx += Kp * ex + exInt;
    gy += Kp * ey + eyInt;
    gz += Kp * ez + ezInt;
  }

  // 四元数微分方程更新
  tempq0 = q0 + (-q1 * gx - q2 * gy - q3 * gz) * halfT;
  tempq1 = q1 + (q0 * gx + q2 * gz - q3 * gy) * halfT;
  tempq2 = q2 + (q0 * gy - q1 * gz + q3 * gx) * halfT;
  tempq3 = q3 + (q0 * gz + q1 * gy - q2 * gx) * halfT;

  // 四元数归一化
  norm = invSqrt(tempq0 * tempq0 + tempq1 * tempq1 + tempq2 * tempq2 +
                 tempq3 * tempq3);
  q0 = tempq0 * norm;
  q1 = tempq1 * norm;
  q2 = tempq2 * norm;
  q3 = tempq3 * norm;
}

// 获取姿态角（yaw/pitch/roll，单位：度）
void ICM45686_GetYawPitchRoll(float *ypr) {
  float accel[3], gyro[3], temp;
  ICM45686_GetRawData(accel, gyro, &temp); // 读取最新数据
  ICM45686_CalibrateGyro();                // 实时校准陀螺仪

  // 陀螺仪数据去零偏并转换为弧度/秒
  float gx = (gyro[0] - gyro_offset[0]) * M_PI / 180.0f;
  float gy = (gyro[1] - gyro_offset[1]) * M_PI / 180.0f;
  float gz = (gyro[2] - gyro_offset[2]) * M_PI / 180.0f;

  // 更新姿态
  IMU_AHRSupdate(gx, gy, gz, accel[0], accel[1], accel[2]);

  // 四元数转欧拉角
  ypr[0] = -atan2(2 * (q1 * q2 + q0 * q3), -2 * (q2 * q2 + q3 * q3) + 1) * 180 /
           M_PI;                                         // yaw
  ypr[1] = -asin(-2 * (q1 * q3 - q0 * q2)) * 180 / M_PI; // pitch
  ypr[2] = atan2(2 * (q2 * q3 + q0 * q1), -2 * (q1 * q1 + q2 * q2) + 1) * 180 /
           M_PI; // roll
}

// 获取原始数据缓存
void ICM45686_GetRawCache(float *cache) {
  memcpy(cache, TTangles_gyro, 7 * sizeof(float));
=======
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
>>>>>>> 05362d2 (feat:进一步改用)
}