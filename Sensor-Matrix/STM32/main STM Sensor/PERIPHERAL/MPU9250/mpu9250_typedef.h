#ifndef IMU45686_TYPEDEF
#define IMU45686_TYPEDEF

#include "stdint.h"
#include "stm32f10x.h"


// -------------------------- 六轴数据结构（总大小：32字节）--------------------------
typedef struct {
    // 1. 辅助字段（4字节）：用于数据同步与有效性判断
    uint16_t pkt_seq;          // 数据包序号（0~65535，接收端判断丢包）
    uint8_t  data_flag;        // 数据状态标志：bit0=Gyro校准完成，bit1=Accel校准完成，bit2=Angle解算有效
    uint8_t  sensor_id;         // 传感器id
    
    // 2. 原始寄存器数据（12字节）：直接存储MPU9250寄存器读取值
    int16_t  gyro[3];      // 陀螺仪原始值：gyro_raw[0]=X轴，gyro_raw[1]=Y轴，gyro_raw[2]=Z轴（16位有符号）
    int16_t  accel[3];     // 加速度计原始值：accel_raw[0]=X轴，accel_raw[1]=Y轴，accel_raw[2]=Z轴（16位有符号）
    
    // 3. 解算后角度数据（12字节）：对接滤波算法输出（单位：度）
    float    pitch;      // 俯仰角（Pitch）：向前为正
    float    roll;       // 横滚角（Roll）：向右为正
    float    yaw;        // 偏航角（Yaw）：六轴无磁力计，精度有限（可选保留/删除）
    
    // 4. 时间戳（4字节）：数据采集时间（毫秒级，用于同步）
    uint32_t timestamp;        // 系统时间（由GetSystemTime()获取，见delay.c）
} IMU45686_DataTypedef;





#endif