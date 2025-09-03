#ifndef MPU9250_TYPEDEF
#define MPU9250_TYPEDEF

#include "stdint.h"
#include "stm32f10x.h"

// -------------------------- MPU9250 配置宏（根据实际硬件配置修改）--------------------------
#define MPU9250_GYRO_RANGE    2000    // 陀螺仪量程：±2000 dps（可选：250/500/1000/2000）
#define MPU9250_ACCEL_RANGE   2       // 加速度计量程：±2 g（可选：2/4/8/16）
// 灵敏度系数（原始值转物理量：参考MPU9250手册）
#define MPU9250_GYRO_SENS     (float)(MPU9250_GYRO_RANGE / 32768.0f)  // 原始值→dps（例：2000/32768≈0.061 dps/LSB）
#define MPU9250_ACCEL_SENS    (float)(MPU9250_ACCEL_RANGE / 32768.0f) // 原始值→g（例：2/32768≈0.000061 g/LSB）

// -------------------------- 六轴数据结构（总大小：32字节）--------------------------
typedef struct {
    // 1. 辅助字段（4字节）：用于数据同步与有效性判断
    uint16_t pkt_seq;          // 数据包序号（0~65535，接收端判断丢包）
    uint8_t  data_flag;        // 数据状态标志：bit0=Gyro校准完成，bit1=Accel校准完成，bit2=Angle解算有效
    uint8_t  sensor_id;         // 传感器id
    
    // 2. 原始寄存器数据（12字节）：直接存储MPU9250寄存器读取值
    int16_t  gyro_raw[3];      // 陀螺仪原始值：gyro_raw[0]=X轴，gyro_raw[1]=Y轴，gyro_raw[2]=Z轴（16位有符号）
    int16_t  accel_raw[3];     // 加速度计原始值：accel_raw[0]=X轴，accel_raw[1]=Y轴，accel_raw[2]=Z轴（16位有符号）
    
    // 3. 解算后角度数据（12字节）：对接滤波算法输出（单位：度）
    float    angle_pitch;      // 俯仰角（Pitch）：向前为正
    float    angle_roll;       // 横滚角（Roll）：向右为正
    float    angle_yaw;        // 偏航角（Yaw）：六轴无磁力计，精度有限（可选保留/删除）
    
    // 4. 时间戳（4字节）：数据采集时间（毫秒级，用于同步）
    uint32_t timestamp;        // 系统时间（由GetSystemTime()获取，见delay.c）
} MPU9250_DataTypedef;

// 全局变量声明（供其他文件调用）
// extern MPU9250_DataTypedef mpu9250_data;

#endif