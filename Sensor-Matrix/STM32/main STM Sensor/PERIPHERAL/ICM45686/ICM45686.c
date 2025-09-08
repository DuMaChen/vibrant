#include "ICM45686.h"
#include "delay.h"

#include "math.h"
#include "spi.h"
#include "stm32f10x_rcc.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>

int setup_imu(int use_ln, int accel_en, int gyro_en);

#define M_PI  (float)3.1415926535
typedef struct
{
    float x;
    float y;
    float z;
} xyz_f_t;

// 姿态解算相关全局变量
static volatile float exInt, eyInt, ezInt;                        // 误差积分
static volatile float q0 = 1.0f, q1 = 0.0f, q2 = 0.0f, q3 = 0.0f; // 四元数
static volatile uint32_t lastUpdate, now;                         // 时间戳
static float gyro_offset[3] = {0};                                // 陀螺仪零偏
xyz_f_t north, west;                                              // 方向向量
static float TTangles_gyro[7]; // 传感器原始数据缓存

/*
 * Error codes
 */
int si_print_error_if_any(int rc) {
  if (rc != 0) {
    switch (rc) {
    case INV_IMU_ERROR:
      printf("Unspecified error (%d)", rc);
      break;
    case INV_IMU_ERROR_TRANSPORT:
      printf("Error occurred at transport level (%d)", rc);
      break;
    case INV_IMU_ERROR_TIMEOUT:
      printf("Action did not complete in the expected time window (%d)", rc);
      break;
    case INV_IMU_ERROR_BAD_ARG:
      printf("Invalid argument provided (%d)", rc);
      break;
    case INV_IMU_ERROR_EDMP_BUF_EMPTY:
      printf("EDMP buffer is empty (%d)", rc);
      break;
    default:
      printf("Unknown error (%d)", rc);
      break;
    }
  }

  return rc;
}

/*******************************************************************************
 * 名    称： icm42688_read_regs
 * 功    能： 连续读取多个寄存器的值
 * 入口参数： reg: 起始寄存器地址 *buf数据指针,uint16_t len长度
 * 出口参数： 无
 * 作　　者： Baxiange
 * 创建日期： 2024-07-25
 * 修    改：
 * 修改日期：
 * 备    注： 使用SPI读取寄存器时要注意:最高位为读写位，详见datasheet page50.
 *******************************************************************************/
static int icm45686_read_regs(uint8_t reg, uint8_t *buf, uint32_t len) {
  reg |= 0x80;
  SPI_IMU_CS = 0;
  /* 写入要读的寄存器地址 */
  SPI2_ReadWriteByte(reg);
  /* 读取寄存器数据 */
  while (len) {
    *buf = SPI2_ReadWriteByte(0x00);
    len--;
    buf++;
  }
  SPI_IMU_CS = 1;
  return 0;
}

static uint8_t io_write_reg(uint8_t reg, uint8_t value) {
  SPI_IMU_CS = 0;
  /* 写入要读的寄存器地址 */
  /* 写入要读的寄存器地址 */
  SPI2_ReadWriteByte(reg);
  /* 读取寄存器数据 */
  SPI2_ReadWriteByte(value);
  SPI_IMU_CS = 1;
  return 0;
}

static int icm45686_write_regs(uint8_t reg, const uint8_t *buf, uint32_t len) {
  int rc;

  for (uint32_t i = 0; i < len; i++) {
    rc = io_write_reg(reg + i, buf[i]);
    if (rc)
      return rc;
  }
  return 0;
}

uint8_t IMU_init(void) {
  // while(!ICM_Init());	   //初始化ICM42688配置
  if (0x00 == setup_imu(1, 1, 1)) {
    Initial_Timer3();
    // initialize quaternion
    q0 = 1.0f; // 初始化四元数
    q1 = 0.0f;
    q2 = 0.0f;
    q3 = 0.0f;
    exInt = 0.0;
    eyInt = 0.0;
    ezInt = 0.0;
    lastUpdate = nowtime; // 更新时间
    now = nowtime;
    return ICM45686_OK;
  }
  printf("IMU ERROR!!\r\n");
  return ICM45686_ERROR;
}

// Initializes IMU device and apply configuration
int setup_imu(int use_ln, int accel_en, int gyro_en) {
  int rc = 0;
  uint8_t whoami = 0;
  inv_imu_int_pin_config_t int_pin_config;
  inv_imu_int_state_t int_config;

  /* Init transport layer */
  icm45686_dev.transport.read_reg = icm45686_read_regs;
  icm45686_dev.transport.write_reg = icm45686_write_regs;
  icm45686_dev.transport.serif_type = UI_SPI4;
  icm45686_dev.transport.sleep_us = delay_us;

  /* Wait 3 ms to ensure device is properly supplied  */
  delay_us(3000);

  /* In SPI, configure slew-rate to prevent bus corruption on
   * DK-SMARTMOTION-REVG */
  if (icm45686_dev.transport.serif_type == UI_SPI3 ||
      icm45686_dev.transport.serif_type == UI_SPI4) {
    drive_config0_t drive_config0;
    drive_config0.pads_spi_slew = DRIVE_CONFIG0_PADS_SPI_SLEW_TYP_10NS;
    rc |= inv_imu_write_reg(&icm45686_dev, DRIVE_CONFIG0, 1,
                            (uint8_t *)&drive_config0);
    SI_CHECK_RC(rc);
    delay_us(2); /* Takes effect 1.5 us after the register is programmed */
  }

  /* Check whoami */
  rc |= inv_imu_get_who_am_i(&icm45686_dev, &whoami);
  SI_CHECK_RC(rc);
  if (whoami != INV_IMU_WHOAMI) {
    INV_MSG(INV_MSG_LEVEL_ERROR, "Erroneous WHOAMI value.");
    INV_MSG(INV_MSG_LEVEL_ERROR, "  - Read 0x%02x", whoami);
    INV_MSG(INV_MSG_LEVEL_ERROR, "  - Expected 0x%02x", INV_IMU_WHOAMI);
    // return -1;
  }

  rc |= inv_imu_soft_reset(&icm45686_dev);
  SI_CHECK_RC(rc);

  /*
   * Configure interrupts pins
   * - Polarity High
   * - Pulse mode
   * - Push-Pull drive
   */
  int_pin_config.int_polarity = INTX_CONFIG2_INTX_POLARITY_HIGH;
  int_pin_config.int_mode = INTX_CONFIG2_INTX_MODE_PULSE;
  int_pin_config.int_drive = INTX_CONFIG2_INTX_DRIVE_PP;
  rc |= inv_imu_set_pin_config_int(&icm45686_dev, INV_IMU_INT1, &int_pin_config);
  SI_CHECK_RC(rc);

  /* Interrupts configuration */
  memset(&int_config, INV_IMU_DISABLE, sizeof(int_config));
  int_config.INV_UI_DRDY = INV_IMU_ENABLE;
  rc |= inv_imu_set_config_int(&icm45686_dev, INV_IMU_INT1, &int_config);
  SI_CHECK_RC(rc);

  /* Set FSR */
  rc |= inv_imu_set_accel_fsr(&icm45686_dev, ACCEL_CONFIG0_ACCEL_UI_FS_SEL_4_G);
  rc |= inv_imu_set_gyro_fsr(&icm45686_dev, GYRO_CONFIG0_GYRO_UI_FS_SEL_1000_DPS);
  SI_CHECK_RC(rc);

  /* Set ODR */
  rc |= inv_imu_set_accel_frequency(&icm45686_dev, ACCEL_CONFIG0_ACCEL_ODR_200_HZ);
  rc |= inv_imu_set_gyro_frequency(&icm45686_dev, GYRO_CONFIG0_GYRO_ODR_200_HZ);
  SI_CHECK_RC(rc);

  /* Set BW = ODR/4 */
  rc |= inv_imu_set_accel_ln_bw(&icm45686_dev,
                                IPREG_SYS2_REG_131_ACCEL_UI_LPFBW_DIV_4);
  rc |=
      inv_imu_set_gyro_ln_bw(&icm45686_dev, IPREG_SYS1_REG_172_GYRO_UI_LPFBW_DIV_4);
  SI_CHECK_RC(rc);

  /* Sensor registers are not available in ULP, so select RCOSC clock to use LP
   * mode. */
  rc |= inv_imu_select_accel_lp_clk(&icm45686_dev, SMC_CONTROL_0_ACCEL_LP_CLK_RCOSC);
  SI_CHECK_RC(rc);

  /* Set power modes */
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

  /* Discard N samples at 50Hz to ignore samples at sensor enabling time */
  //	if (accel_en)
  //		discard_accel_samples = (ACC_STARTUP_TIME_US / 20000) + 1;
  //	if (gyro_en)
  //		discard_gyro_samples = (GYR_STARTUP_TIME_US / 20000) + 1;

  SI_CHECK_RC(rc);

  return rc;
}


/************************** 数据读取与处理 **************************/
// 读取原始传感器数据
int ICM45686_GetRawData(float accel_mg[3], float gyro_dps[3],
                        float *temp_degc) {
  int rc = 0;
  inv_imu_sensor_data_t d;

  rc |= inv_imu_get_register_data(&icm45686_dev, &d);
  SI_CHECK_RC(rc);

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
    //printf("陀螺仪校准完成\r\n");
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
}