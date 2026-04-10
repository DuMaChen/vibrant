/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 2.0.0, 260407
	
	ICM45686.c

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "ICM45686.h"
#include "delay.h"
#include "inv_imu.h"
#include "inv_imu_defs.h"
#include "inv_imu_driver.h"
#include "math.h"
#include "spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_spi.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>

// 设备结构体（全局唯一）
static inv_imu_device_t icm45686_dev;

#define M_PI (float)3.1415926535
	
typedef struct {
  float x;
  float y;
  float z;
} xyz_f_t;

// 姿态解算相关全局变量
static volatile float exInt, eyInt, ezInt;                        // 误差积分
static volatile float q0 = 1.0f, q1 = 0.0f, q2 = 0.0f, q3 = 0.0f; // 四元数
static volatile uint32_t lastUpdate_us;                         // 时间戳
// 全局零偏数组（原始 LSB 单位）
static float gyro_offset[3] = {0, 0, 0};                                 // 陀螺仪零偏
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
    printf("Hardware Initialize failed!\r\n");
    return ICM45686_ERROR;
  }

  delay_ms(200);
  // 检查WHOAMI
  rc = inv_imu_get_who_am_i(&icm45686_dev, &whoami);
  if (rc != 0 || whoami != ICM45686_WHO_AM_I) {
    // printf("WHOAMI Error: Read: 0x%02x, Expected: 0x%02x\r\n", whoami,
    // ICM45686_WHO_AM_I);
    //		ICM45686_ERROR;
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
  delay_ms(350);
  lastUpdate_us = get_global_micros();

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
//static void calGyroVariance(float data[], int length, float sqrResult[],
//                            float avgResult[]) {
//  static double Gyro_fill[3][300] = {0};
//  static double Gyro_total[3] = {0};
//  static double sqrGyro_total[3] = {0};
//  static int GyroinitFlag = 0;
//  static int GyroCount = 0;
//  double tmplen = length;

//  for (int i = 0; i < 3; i++) {
//    if (GyroinitFlag) {
//      Gyro_total[i] -= Gyro_fill[i][GyroCount];
//      sqrGyro_total[i] -= Gyro_fill[i][GyroCount] * Gyro_fill[i][GyroCount];
//    }
//    Gyro_fill[i][GyroCount] = data[i];
//    Gyro_total[i] += data[i];
//    sqrGyro_total[i] += data[i] * data[i];
//  }

//  GyroCount++;
//  if (GyroCount >= length) {
//    GyroCount = 0;
//    GyroinitFlag = 1;
//  }

//  if (GyroinitFlag) {
//    for (int i = 0; i < 3; i++) {
//      avgResult[i] = (float)(Gyro_total[i] / tmplen);
//      sqrResult[i] =
//          (float)((sqrGyro_total[i] - Gyro_total[i] * Gyro_total[i] / tmplen) /
//                  tmplen);
//    }
//  } else {
//    for (int i = 0; i < 3; i++) {
//      avgResult[i] = 0;
//      sqrResult[i] = 100;
//    }
//  }
//}

// 校准陀螺仪零偏
void ICM45686_CalibrateGyro(float gyro[3]) {
  static float Gyro_fill[3][100] = {0}; // 优化：由 double[300] 改为 float[100]，大幅节约RAM
  static int GyroCount = 0;
  static int CalCount = 0;
  static int is_filled = 0;
  
  // 存入新数据
  Gyro_fill[0][GyroCount] = gyro[0];
  Gyro_fill[1][GyroCount] = gyro[1];
  Gyro_fill[2][GyroCount] = gyro[2];
  
  GyroCount++;
  if (GyroCount >= 100) {
      GyroCount = 0;
      is_filled = 1;
  }

  // 数组未满前不进行校准
  if (!is_filled) return;

  // 安全遍历求和（杜绝浮点相消导致的长期漂移）
  float sum[3] = {0}, sum_sq[3] = {0};
  for (int i = 0; i < 100; i++) {
      for(int axis=0; axis<3; axis++) {
          sum[axis] += Gyro_fill[axis][i];
          sum_sq[axis] += Gyro_fill[axis][i] * Gyro_fill[axis][i];
      }
  }

  float variance[3];
  for (int axis = 0; axis < 3; axis++) {
      float mean = sum[axis] / 100.0f;
      // 方差 = E[X^2] - (E[X])^2
      variance[axis] = (sum_sq[axis] / 100.0f) - (mean * mean);
  }

  // 判断是否处于绝对静止状态（阈值 0.02f 对应 dps 已经非常严格）
  if (variance[0] < 0.02f && variance[1] < 0.02f && variance[2] < 0.02f) {
      CalCount++;
      if (CalCount >= 100) { // 连续约 1 秒静止
          gyro_offset[0] = sum[0] / 100.0f;
          gyro_offset[1] = sum[1] / 100.0f;
          gyro_offset[2] = sum[2] / 100.0f;
          exInt = eyInt = ezInt = 0.0f; // 重置积分，消除累积误差
          CalCount = 0;
          // printf("Gyro Calibrated!\r\n"); // 调试用
      }
  } else {
      CalCount = 0; // 一旦有震动，打断校准计时
  }
}

// Mahony 算法增益
#define Kp 0.5f 
#define Ki 0.001f
/**
 * @brief  获取AI模型所需的四元数和线性加速度特征
 * @param  quat_out     输出参数：四元数数组 (缩放系数 10000)
 * @param  lin_acc_out  输出参数：线性加速度数组 (单位 mg)
 * @param  raw_acc      输出参数：供直接打包的原始加速度
 * @param  raw_gyro     输出参数：供直接打包的原始角速度
 */
void ICM45686_GetAHRSFeatures(int16_t *quat_out, int16_t *lin_acc_out, int16_t *raw_acc_out, int16_t *raw_gyro_out) 
{
    float accel[3], gyro[3], temp;
    
    // 假设此函数读取后，accel已经是g，gyro已经是dps
    ICM45686_GetRawData(accel, gyro, &temp); 
    
    // 执行实时校准
    ICM45686_CalibrateGyro(gyro);

    // 1. 保存原始 16 位 LSB 数据供无线发送 (逆向除以 SCALE)
    // 这样上位机收到后依然能还原出真实的 float，同时无线端只传输 2字节
    for(int i=0; i<3; i++) {
        raw_acc_out[i]  = (int16_t)(accel[i] / ACCEL_SCALE);
        raw_gyro_out[i] = (int16_t)(gyro[i] / GYRO_SCALE);
    }

    // 2. 陀螺仪去零偏并转换为 rad/s 
    float gx = (gyro[0] - gyro_offset[0]) * (M_PI / 180.0f);
    float gy = (gyro[1] - gyro_offset[1]) * (M_PI / 180.0f);
    float gz = (gyro[2] - gyro_offset[2]) * (M_PI / 180.0f);

    // 3. 计算时间间隔 dt (微秒时钟)
    uint32_t now = get_global_micros(); 
    if (lastUpdate_us == 0) lastUpdate_us = now; 
    float dt = (float)(now - lastUpdate_us) / 1000000.0f;
    lastUpdate_us = now;
    float halfT = dt * 0.5f;

    // 4. 加速度计数据归一化
    // 注意：accel 已经是 g 为单位，直接用即可，不需要再除系数
    float ax = accel[0], ay = accel[1], az = accel[2];
    float norm = invSqrt(ax * ax + ay * ay + az * az);
    ax *= norm; ay *= norm; az *= norm;

    // 5. Mahony 核心解算
    float vx = 2.0f * (q1 * q3 - q0 * q2);
    float vy = 2.0f * (q0 * q1 + q2 * q3);
    float vz = q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3;

    float ex = ay * vz - az * vy;
    float ey = az * vx - ax * vz;
    float ez = ax * vy - ay * vx;

    exInt += ex * Ki * halfT;
    eyInt += ey * Ki * halfT;
    ezInt += ez * Ki * halfT;

    gx += Kp * ex + exInt;
    gy += Kp * ey + eyInt;
    gz += Kp * ez + ezInt;

    float tempq0 = q0 + (-q1 * gx - q2 * gy - q3 * gz) * halfT;
    float tempq1 = q1 + ( q0 * gx + q2 * gz - q3 * gy) * halfT;
    float tempq2 = q2 + ( q0 * gy - q1 * gz + q3 * gx) * halfT;
    float tempq3 = q3 + ( q0 * gz + q1 * gy - q2 * gx) * halfT;

    norm = invSqrt(tempq0 * tempq0 + tempq1 * tempq1 + tempq2 * tempq2 + tempq3 * tempq3);
    q0 = tempq0 * norm; q1 = tempq1 * norm; q2 = tempq2 * norm; q3 = tempq3 * norm;

    // 6. 核心特征输出：计算剥离重力的“纯线性加速度” (mg)
    // accel[i]是带重力的绝对物理加速度(g)，v系列是1g重力在各轴的投影
    lin_acc_out[0] = (int16_t)((accel[0] - vx) * 1000.0f);
    lin_acc_out[1] = (int16_t)((accel[1] - vy) * 1000.0f);
    lin_acc_out[2] = (int16_t)((accel[2] - vz) * 1000.0f);

    // 7. 核心特征输出：缩放四元数
    quat_out[0] = (int16_t)(q0 * 10000.0f);
    quat_out[1] = (int16_t)(q1 * 10000.0f);
    quat_out[2] = (int16_t)(q2 * 10000.0f);
    quat_out[3] = (int16_t)(q3 * 10000.0f);
}

// 获取姿态角（yaw/pitch/roll，单位：度）
//void ICM45686_GetYawPitchRoll(float *ypr) {
//  float accel[3], gyro[3], temp;
//  ICM45686_GetRawData(accel, gyro, &temp); // 读取最新数据
//  ICM45686_CalibrateGyro();                // 实时校准陀螺仪

//  // 陀螺仪数据去零偏并转换为弧度/秒
//  float gx = (gyro[0] - gyro_offset[0]) * M_PI / 180.0f;
//  float gy = (gyro[1] - gyro_offset[1]) * M_PI / 180.0f;
//  float gz = (gyro[2] - gyro_offset[2]) * M_PI / 180.0f;

//  // 更新姿态
//  IMU_AHRSupdate(gx, gy, gz, accel[0], accel[1], accel[2]);

//  // 四元数转欧拉角
//  ypr[0] = -atan2(2 * (q1 * q2 + q0 * q3), -2 * (q2 * q2 + q3 * q3) + 1) * 180 /
//           M_PI;                                         // yaw
//  ypr[1] = -asin(-2 * (q1 * q3 - q0 * q2)) * 180 / M_PI; // pitch
//  ypr[2] = atan2(2 * (q2 * q3 + q0 * q1), -2 * (q1 * q1 + q2 * q2) + 1) * 180 /
//           M_PI; // roll
//}

// 获取原始数据缓存
void ICM45686_GetRawCache(float *cache) {
  memcpy(cache, TTangles_gyro, 7 * sizeof(float));
}

// 进入深度关闭模式（紧急停止用）
void ICM45686_EnterShutdown(void) {
  // 关闭加速度计和陀螺仪
  inv_imu_set_accel_mode(&icm45686_dev, PWR_MGMT0_ACCEL_MODE_OFF);
  inv_imu_set_gyro_mode(&icm45686_dev, PWR_MGMT0_GYRO_MODE_OFF);
}

// 进入低功耗模式（停止信号用）
void ICM45686_EnterLowPower(void) {
  // 切换到低功耗模式（保留数据输出但降低采样率）
  inv_imu_set_accel_mode(&icm45686_dev, PWR_MGMT0_ACCEL_MODE_LP);
  inv_imu_set_gyro_mode(&icm45686_dev, PWR_MGMT0_GYRO_MODE_LP);
  inv_imu_set_accel_frequency(&icm45686_dev,
                              ACCEL_CONFIG0_ACCEL_ODR_50_HZ); // 降低采样率
  inv_imu_set_gyro_frequency(&icm45686_dev, GYRO_CONFIG0_GYRO_ODR_50_HZ);
}

// 从低功耗恢复正常模式（唤醒用）
void ICM45686_EnterNormalMode(void) {
  // 恢复到初始化时的正常模式
  inv_imu_set_accel_mode(&icm45686_dev, PWR_MGMT0_ACCEL_MODE_LN); // 低噪声模式
  inv_imu_set_gyro_mode(&icm45686_dev, PWR_MGMT0_GYRO_MODE_LN);
  inv_imu_set_accel_frequency(&icm45686_dev,
                              ACCEL_CONFIG0_ACCEL_ODR_200_HZ); // 恢复采样率
  inv_imu_set_gyro_frequency(&icm45686_dev, GYRO_CONFIG0_GYRO_ODR_200_HZ);
}