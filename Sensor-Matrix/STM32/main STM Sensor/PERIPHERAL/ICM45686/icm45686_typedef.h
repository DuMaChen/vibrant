#ifndef IMU45686_TYPEDEF
#define IMU45686_TYPEDEF

#include "stdint.h"
#include "stm32f10x.h"


// -------------------------- 六轴数据结构（总大小：64字节）--------------------------
// 修改后的数据结构（64字节）
typedef struct {
    // 1. 辅助字段（4字节）
    uint16_t pkt_seq;          // 数据包序号
    uint8_t  data_flag;        // 数据状态标志
    uint8_t  sensor_id;        // 传感器id
    
    // 2. 原始寄存器数据（12字节）
    int16_t  gyro[3];          // 陀螺仪数据
    int16_t  accel[3];         // 加速度计数据
    
    // 3. 解算后角度数据（12字节）
    float    pitch;            // 俯仰角
    float    roll;             // 横滚角
    float    yaw;              // 偏航角
    
    // 4. 时间戳（4字节）
    uint32_t timestamp;        // 系统时间
    
    // 5. 扩充字段（32字节，填充至64字节）
    float    temp;             // 温度数据（新增）
    uint8_t  reserved[28];     // 预留字段
} IMU45686_DataTypedef;





#endif