/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 2.2.1, 260422
	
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

static ICM_CalibState_t  s_calib_state    = ICM_CALIB_IDLE;
static ICM_CalibResult_t s_calib_result   = {{0}, {0}, 0};

static uint32_t s_calib_phase_start_ms = 0; // 当前阶段起始时间戳
static uint32_t s_calib_last_sample_ms = 0; // 上次采样时间戳
static int s_calib_sample_idx     = 0; // 已采集样本计数

// 球面均值工作变量（浮点，避免Q15累积误差
static float s_qmean[4] = {1.0f, 0.0f, 0.0f, 0.0f};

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

/**
 * 获取当前毫秒时间戳
 * get_global_micros() 在本文件已使用，直接复用
 */
static inline uint32_t calib_get_ms(void)
{
    return get_global_micros() / 1000UL;
}

/**
 * 四元数点积（浮点）
 */
static float calib_qdot(const float a[4], const float b[4])
{
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3];
}

/**
 * 四元数原地归一化
 * 复用 invSqrt()，与 Mahony 核心保持一致
 */
static void calib_qnorm(float q[4])
{
    float sq = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
    if (sq < 1e-10f) {
        /* 退化：重置为单位四元数 */
        q[0] = 1.0f; q[1] = q[2] = q[3] = 0.0f;
        return;
    }
    float inv = invSqrt(sq); /* 直接复用文件内的快速倒数平方根 */
    q[0] *= inv; q[1] *= inv; q[2] *= inv; q[3] *= inv;
}


/**

 * 带半球一致性校正的迭代加权 LERP + 归一化
 *   ① 若 dot(q_mean, q_new) < 0，翻转 q_new（统一半球）
 *   ② q_mean = normalize( (1-α)*q_mean + α*q_new )
 *      其中 α = 1/(sample_index+1)，保证每帧权重相等
 *
 * 在四元数姿态差 < 5° 时，LERP+归一化与真SLERP误差 < 0.01°，
 * 完全满足校准精度需求，且无 acos/sin 运算，适合M3内核。
 *
 * @param q_mean        当前均值（原地更新）
 * @param q_new         新采样四元数（只读）
 * @param sample_index  当前采样序号（0-based，第0帧用于初始化，不调用本函数）
 */
static void calib_slerp_mean_update(float q_mean[4],
                                    const float q_new_raw[4],
                                    int sample_index)
{
    float q_new[4] = {
        q_new_raw[0], q_new_raw[1],
        q_new_raw[2], q_new_raw[3]
    };

    /* ① 半球一致性：确保 q_new 与 q_mean 在同一半球 */
    if (calib_qdot(q_mean, q_new) < 0.0f) {
        q_new[0] = -q_new[0];
        q_new[1] = -q_new[1];
        q_new[2] = -q_new[2];
        q_new[3] = -q_new[3];
    }

    /* ② 加权融合：alpha为新样本权重，保证历史样本等权 */
    /* sample_index >= 1（第0帧直接初始化q_mean，不走此函数） */
    float alpha = 1.0f / (float)(sample_index + 1);
    float beta  = 1.0f - alpha;

    q_mean[0] = beta * q_mean[0] + alpha * q_new[0];
    q_mean[1] = beta * q_mean[1] + alpha * q_new[1];
    q_mean[2] = beta * q_mean[2] + alpha * q_new[2];
    q_mean[3] = beta * q_mean[3] + alpha * q_new[3];

    /* ③ 归一化，保持单位四元数约束 */
    calib_qnorm(q_mean);
}

/**
 * 读取 Mahony 当前输出四元数（浮点，直接访问全局变量）
 * 与 ICM45686_GetAHRSFeatures() 共享同一组 q0~q3，天然同步。
 */
static void calib_read_current_quat(float q_out[4])
{
    /* 
     * q0~q3 是本文件的 static volatile float，
     * 此函数与 ICM45686_GetAHRSFeatures() 在同一编译单元内，
     * 可直接访问，无需额外接口。
     */
    q_out[0] = q0;  /* w */
    q_out[1] = q1;  /* x */
    q_out[2] = q2;  /* y */
    q_out[3] = q3;  /* z */
}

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
        raw_gyro_out[i] = (int16_t)fmaxf(-32767.0f, 
                    fminf(32767.0f, gyro[i] / GYRO_SCALE));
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

    // 6. 核心特征输出：缩放四元数
    quat_out[0] = (int16_t)(q0 * 32768.0f);  // 注意 q=1.0时溢出，需clamp
		quat_out[1] = (int16_t)(q1 * 32768.0f);
		quat_out[2] = (int16_t)(q2 * 32768.0f);
		quat_out[3] = (int16_t)(q3 * 32768.0f);
		
    quat_out[0] = (int16_t)fmaxf(-32767.0f, fminf(32767.0f, q0 * 32768.0f));
		quat_out[1] = (int16_t)fmaxf(-32767.0f, fminf(32767.0f, q1 * 32768.0f));
		quat_out[2] = (int16_t)fmaxf(-32767.0f, fminf(32767.0f, q2 * 32768.0f));
		quat_out[3] = (int16_t)fmaxf(-32767.0f, fminf(32767.0f, q3 * 32768.0f));
		
		// 使用新的四元数，重新计算vx, vy, vz以消除帧误差
		vx = 2.0f * (q1 * q3 - q0 * q2);
    vy = 2.0f * (q0 * q1 + q2 * q3);
    vz = q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3;
		
		// 7. 核心特征输出：计算剥离重力的“纯线性加速度” (mg)
    // accel[i]是带重力的绝对物理加速度(g)，v系列是1g重力在各轴的投影
    // linear_acc 修复：先将 accel 从 mg 转为 g 再剥离重力
		lin_acc_out[0] = (int16_t)((accel[0] / 1000.0f - vx) * 1000.0f);
		lin_acc_out[1] = (int16_t)((accel[1] / 1000.0f - vy) * 1000.0f);
		lin_acc_out[2] = (int16_t)((accel[2] / 1000.0f - vz) * 1000.0f);
		// 结果单位：mg，范围约 ±2000mg（运动时），int16_t可容纳

}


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

/**
 * @brief 启动校准流程
 *        调用前需确保 ICM45686_EnterNormalMode() 已执行
 */
void ICM45686_CalibStart(void)
{
    s_calib_state          = ICM_CALIB_WARMUP;
    s_calib_phase_start_ms = calib_get_ms();
    s_calib_last_sample_ms = s_calib_phase_start_ms;
    s_calib_sample_idx     = 0;

    s_qmean[0] = 1.0f;
    s_qmean[1] = s_qmean[2] = s_qmean[3] = 0.0f;

    s_calib_result.valid = 0;

    /*
     * 注意：不重置 q0~q3 和 Mahony 积分项。
     * 理由：若 IMU 已经收敛过一次（如上电 IDLE 阶段），
     *       保留历史状态让 Mahony 继续积分比冷启动收敛更快。
     *       5s warmup 足以消除上层命令切换带来的瞬态扰动。
     */
}

/**
 * @brief 校准状态机驱动函数
 *
 * 必须在 Mahony 计算之后调用，确保读到的 q0~q3 是本帧最新值。
 * 典型调用位置：主循环中 ICM45686_GetAHRSFeatures() 之后，
 * 或与其同频率的定时器任务中。
 *
 * 内部时序（总耗时约 5.5s）：
 *   [0   ~ 5000ms] WARMUP  ：Mahony 自由收敛，不采样
 *   [5000~ 5500ms] SAMPLING：每 10ms 采一帧，共 50 帧，球面均值
 *   完成后切换至 DONE / FAILED
 */
void ICM45686_CalibTick(void)
{
    if (s_calib_state == ICM_CALIB_IDLE   ||
        s_calib_state == ICM_CALIB_DONE   ||
        s_calib_state == ICM_CALIB_FAILED) {
        return;
    }

    uint32_t now_ms = calib_get_ms();

    /* ── 阶段1：等待 Mahony 收敛 ────────────────────────────── */
    if (s_calib_state == ICM_CALIB_WARMUP) {
        if ((now_ms - s_calib_phase_start_ms) >= ICM_CALIB_WARMUP_MS) {
            /* 切换到采样阶段，读第 0 帧初始化球面均值 */
            float q_init[4];
            calib_read_current_quat(q_init);
            calib_qnorm(q_init);

            s_qmean[0] = q_init[0];
            s_qmean[1] = q_init[1];
            s_qmean[2] = q_init[2];
            s_qmean[3] = q_init[3];

            s_calib_sample_idx     = 1; /* 第0帧已用于初始化 */
            s_calib_last_sample_ms = now_ms;
            s_calib_state          = ICM_CALIB_SAMPLING;
        }
        return; /* warmup阶段无论是否到时间都直接返回 */
    }

    /* ── 阶段2：球面均值采样 ────────────────────────────────── */
    if (s_calib_state == ICM_CALIB_SAMPLING) {

        /* 控制采样间隔，避免过度采样导致相邻帧高度相关 */
        if ((now_ms - s_calib_last_sample_ms) < ICM_CALIB_SAMPLE_INTERVAL_MS) {
            return;
        }
        s_calib_last_sample_ms = now_ms;

        /* 读取当前 Mahony 输出四元数 */
        float q_cur[4];
        calib_read_current_quat(q_cur);
        calib_qnorm(q_cur);

        /* ── 抖动检测 ─────────────────────────────────────────
         * 计算当前帧与球面均值的夹角余弦值。
         * 半球对齐后取绝对值，避免 q 与 -q 等价带来的误判。
         * dot < JITTER_COS（约 cos 2°）说明佩戴者在动，终止校准。
         */
        float dot = calib_qdot(s_qmean, q_cur);
        if (dot < 0.0f) dot = -dot;

        if (dot < ICM_CALIB_JITTER_COS) {
            s_calib_state        = ICM_CALIB_FAILED;
            s_calib_result.valid = 0;
            return;
        }

        /* ── 球面均值更新 ───────────────────────────────────── */
        calib_slerp_mean_update(s_qmean, q_cur, s_calib_sample_idx);
        s_calib_sample_idx++;

        /* ── 采样完成 ────────────────────────────────────────── */
        if (s_calib_sample_idx >= ICM_CALIB_SAMPLE_COUNT) {

            calib_qnorm(s_qmean); /* 最终归一化 */

            /* 写入浮点结果 */
            s_calib_result.q[0] = s_qmean[0]; /* w */
            s_calib_result.q[1] = s_qmean[1]; /* x */
            s_calib_result.q[2] = s_qmean[2]; /* y */
            s_calib_result.q[3] = s_qmean[3]; /* z */

            /*
             * 写入 Q15 整型结果（供 Payload_IMU_t 打包）
             * 与 ICM45686_GetAHRSFeatures() 中的编码方式完全一致：
             *   乘以 32768.0f 后 clamp 到 [-32767, 32767]
             */
            for (int i = 0; i < 4; i++) {
                float scaled = s_qmean[i] * 32768.0f;
                if (scaled >  32767.0f) scaled =  32767.0f;
                if (scaled < -32767.0f) scaled = -32767.0f;
                s_calib_result.q_i16[i] = (int16_t)scaled;
            }

            s_calib_result.valid = 1;
            s_calib_state        = ICM_CALIB_DONE;
        }
    }
}

/* 状态查询接口 */
ICM_CalibState_t ICM45686_CalibGetState(void) { return s_calib_state; }
uint8_t ICM45686_CalibIsDone(void)   { return (s_calib_state == ICM_CALIB_DONE);   }
uint8_t ICM45686_CalibIsFailed(void) { return (s_calib_state == ICM_CALIB_FAILED); }

const ICM_CalibResult_t* ICM45686_CalibGetRef(void)
{
    return &s_calib_result;
}

void ICM45686_CalibReset(void)
{
    s_calib_state        = ICM_CALIB_IDLE;
    s_calib_result.valid = 0;
}
