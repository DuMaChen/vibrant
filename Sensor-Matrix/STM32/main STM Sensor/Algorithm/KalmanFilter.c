#include "KalmanFilter.h"
#include "ICM45686.h"
#include "math.h"

#define RAD_TO_DEG 57.2957795 // 180/PI

Kalman_t KalmanX = {
    .Q_angle = 0.001f,
    .Q_bias = 0.003f,
    .R_measure = 0.03f
};

Kalman_t KalmanY = {
    .Q_angle = 0.001f,
    .Q_bias = 0.003f,
    .R_measure = 0.03f,
};

double Kalman_getAngle(Kalman_t *Kalman, double newAngle, double newRate, double dt)
{
    double rate = newRate - Kalman->bias;
    Kalman->angle += dt * rate;

    Kalman->P[0][0] += dt * (dt * Kalman->P[1][1] - Kalman->P[0][1] - Kalman->P[1][0] + Kalman->Q_angle);
    Kalman->P[0][1] -= dt * Kalman->P[1][1];
    Kalman->P[1][0] -= dt * Kalman->P[1][1];
    Kalman->P[1][1] += Kalman->Q_bias * dt;

    double S = Kalman->P[0][0] + Kalman->R_measure;
    double K[2];
    K[0] = Kalman->P[0][0] / S;
    K[1] = Kalman->P[1][0] / S;

    double y = newAngle - Kalman->angle;
    Kalman->angle += K[0] * y;
    Kalman->bias  += K[1] * y;

    double P00_temp = Kalman->P[0][0];
    double P01_temp = Kalman->P[0][1];

    Kalman->P[0][0] -= K[0] * P00_temp;
    Kalman->P[0][1] -= K[0] * P01_temp;
    Kalman->P[1][0] -= K[1] * P00_temp;
    Kalman->P[1][1] -= K[1] * P01_temp;

    return Kalman->angle;
};

// 全局卡尔曼实例（已在KalmanFilter.c中定义）
extern Kalman_t KalmanX, KalmanY;

// 用ICM45686数据更新卡尔曼滤波
void ICM45686_Kalman_UpdateAngles(uint32_t last_timestamp, MPU9250_DataTypedef *icm45686_data)
{
    // 1. 读取原始传感器数据
    int16_t accel_raw[3], gyro_raw[3];
    ICM45686_SPI_ReadRawData(gyro_raw, accel_raw);

    icm45686_data->accel_raw[0] = accel_raw[0];
    icm45686_data->accel_raw[1] = accel_raw[1];
    icm45686_data->accel_raw[2] = accel_raw[2];

    icm45686_data->gyro_raw[0] = gyro_raw[0];
    icm45686_data->gyro_raw[1] = gyro_raw[1];
    icm45686_data->gyro_raw[2] = gyro_raw[2];
    
    // 2. 转换原始数据为物理单位
    // 加速度计：原始值→g
    float accel_x = accel_raw[0] * MPU9250_ACCEL_SENS;
    float accel_y = accel_raw[1] * MPU9250_ACCEL_SENS;
    float accel_z = accel_raw[2] * MPU9250_ACCEL_SENS;
    
    // 陀螺仪：原始值→dps
    float gyro_x = gyro_raw[0] * MPU9250_GYRO_SENS;  // 绕X轴角速度（影响横滚角）
    float gyro_y = gyro_raw[1] * MPU9250_GYRO_SENS;  // 绕Y轴角速度（影响俯仰角）
    
    // 3. 计算时间间隔dt（单位：秒）
    float dt = 0.0f;
    if (last_timestamp != 0 && icm45686_data->timestamp > last_timestamp)
    {
        dt = (icm45686_data->timestamp - last_timestamp) / 1000.0f;  // 毫秒→秒
    }
    last_timestamp = icm45686_data->timestamp;
    
    // 4. 从加速度计计算初始角度（静态参考）
    float pitch_acc = atan2(-accel_x, sqrt(accel_y * accel_y + accel_z * accel_z)) * RAD_TO_DEG;
    float roll_acc  = atan2(accel_y, accel_z) * RAD_TO_DEG;
    
    // 5. 应用卡尔曼滤波（首次运行时dt为0，直接使用加速度计角度初始化）
    if (dt > 0.0f)
    {
        // 俯仰角（Pitch）滤波：使用Y轴陀螺仪数据
        icm45686_data->angle_pitch = Kalman_getAngle(&KalmanY, pitch_acc, gyro_y, dt);
        
        // 横滚角（Roll）滤波：使用X轴陀螺仪数据
        icm45686_data->angle_roll = Kalman_getAngle(&KalmanX, roll_acc, gyro_x, dt);
    }
    else
    {
        // 初始化角度（首次运行）
        icm45686_data->angle_pitch = pitch_acc;
        icm45686_data->angle_roll = roll_acc;
    }
    
    // 6. 更新状态标志
    icm45686_data->data_flag |= 0x04;  // 设置bit2：Angle解算有效
}


