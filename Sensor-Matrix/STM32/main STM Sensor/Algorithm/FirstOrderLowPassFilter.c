#include "FirstOrderLowPassFilter.h"
#include "mpu9250_typedef.h"

FOLPF_t FOLPF_anglex= {
    .weight = 0.02f
};

FOLPF_t FOLPF_angley= {
    .weight = 0.02f
};


// 全局低通滤波实例（已在FirstOrderLowPassFilter.c中定义）
extern FOLPF_t FOLPF_anglex, FOLPF_angley;

// 示例：用MPU9250数据更新低通滤波（以Pitch角为例）
void LPF_UpdateWithMPU(MPU9250_DataTypedef *data, float dt) {
    // 1. 原始陀螺仪数据→物理量（dps→rad/s）
    float gyro_pitch = data->gyro_raw[0] * MPU9250_GYRO_SENS * (3.1415926f / 180.0f);
    
    // 2. 调用低通滤波算法（直接传入数据结构字段）
    FirstOrderLowPassFilter(&FOLPF_anglex, data->angle_pitch, gyro_pitch, dt);
    
    // 3. 滤波后角度回写数据结构
    data->angle_pitch = FOLPF_anglex.angle;
}

void FirstOrderLowPassFilter(FOLPF_t *FOLPF_angle,float angle_m, float gyro_m, float dt)
{
    FOLPF_angle->angle = FOLPF_angle->weight * angle_m+ (1 - FOLPF_angle->weight) * (FOLPF_angle->angle + gyro_m * dt);
}

