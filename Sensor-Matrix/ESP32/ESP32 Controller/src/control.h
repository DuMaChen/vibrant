#ifndef _COMM_TYPEDEF_HPP_
#define _COMM_TYPEDEF_HPP_

#include <stdint.h>

// 控制信号数据结构（64字节）
typedef struct {
    uint8_t main_id;           // 上位机ID (0-255)
    uint8_t target_id;         // 目标ID (0-255)
    uint8_t start_stop;         // 启停信号: 0=待机, 1=活跃
    uint8_t pause_resume;       // 暂停信号: 0=恢复, 1=暂停
    uint8_t checksum;           // 校验和: 前63字节累加和低8位
    uint8_t reserved[59];       // 预留字段，填充0
} CtrlSignalTypedef;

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

uint8_t calc_checksum(const uint8_t *data, uint16_t len);

uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal);

uint8_t boot_sensors(void);
uint8_t reset_sensors(void);
uint8_t start_recoring(void);
uint8_t stop_recoring(void);
uint8_t pause_recording(void);
uint8_t resume_recording(void);
uint8_t analyze_ack(uint8_t *ack_data);

#endif // _COMM_TYPEDEF_HPP_