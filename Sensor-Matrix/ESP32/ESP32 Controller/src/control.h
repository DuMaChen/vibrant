/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 1.1.1, 260128

        control.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef _COMM_TYPEDEF_HPP_
#define _COMM_TYPEDEF_HPP_

#include "Si24R1.h"
#include <stdint.h>

#define CONTROLLER_ID 0xFE

#define VERSION_TYPE 0x0100 // 版本号: 主控版本号为1.0.0，低8位为信号类型

#define CTRL_SIGNAL_LEN 64

#define TARGET_BROADCAST 0xff // 广播地址

#define COMM_FLAG_SYN 0x01     // 同步
#define COMM_FLAG_ACK 0x02     // 确认
#define COMM_FLAG_URG 0x04     // 紧急数据
#define COMM_FLAG_RST 0x08     // 重置连接
#define COMM_FLAG_FIN 0x10     // 结束连接
#define COMM_FLAG_PSH 0x20     // 推送
#define COMM_FLAG_TIMEOUT 0x40 // 超时
#define COMM_FLAG_ERROR 0x80   // 错误

// 控制信号类型，按小端序优先级从高到低
#define CTRL_SIGNAL_EMERGENCY_STOP 0x80 // 紧急停止
#define CTRL_SIGNAL_RESET 0x40          // 复位
#define CTRL_SIGNAL_STOP 0x20           // 停止录制
#define CTRL_SIGNAL_PAUSE 0x10          // 暂停录制
#define CTRL_SIGNAL_RESUME 0x08         // 恢复录制
#define CTRL_SIGNAL_START 0x04          // 开始
#define CTRL_SIGNAL_CALIBRATE 0x02 // 校准ICM陀螺仪，仅在PAUSE、STOP状态下有效
#define CTRL_SIGNAL_SYNC 0x01      // 时间戳同步

#define RESERVED_SIZE 4

#define ICM_RAW_DATA_VALID 0xF1     // 原始数据有效数据标志
#define ICM_YAWPITCHROLL_VALID 0xF2 // 解算后角度数据有效数据标志
#define ICM_TIME_VALID 0xF4         // 时间戳有效数据标志
#define ICM_DATA_RESERVED 0xF8      // 保留标志

// 控制信号数据结构（严格32字节，packed）
typedef struct __attribute__((packed)) {
  // === 基础头部 (16字节) ===
  uint8_t main_id;       // 发送者ID
  uint8_t target_id;     // 目标ID
  uint16_t version_type; // 版本(高8位)+类型(低8位)
  uint32_t sequence_num; // 本包序列号
  uint32_t timestamp;    // 时间戳(微秒)

  // === 控制与标志 (4字节) ===
  uint8_t control_signal; // 控制命令位域
  uint8_t comm_flag;      // 通信标志位域
  uint8_t checksum;       // 校验和
  uint8_t alloc_id;       // 分配的设备ID

  // === 地址与重传 (12字节) ===
  uint8_t unicast_addr[5]; // 单播地址

  // 【新增】ACK确认序列号 - 用于NAK时指明"我收到了/没收到哪一包"
  // 正常ACK: 填入收到的包的sequence_num
  // NAK: 填入期望收到但未收到的sequence_num
  uint32_t acknowledged_seq;

  // 【新增】TTL - 生存时间，也用于重传计数
  // 初始值: 3 (最大重传次数)
  // 每重传一次减1，到0则放弃
  uint8_t ttl;

  // === 扩展标志与预留 (2字节) ===
  // 【新增】packet_type - 区分包类型，避免依赖位域判断
  // 0x00: 普通控制包
  // 0x01: 数据包(IMU数据，但实际IMU是另一结构，这里保留)
  // 0xF0: NAK重传请求
  // 0xF1: NAK响应(重传的数据)
  // 0xF2: 心跳/保活
  uint8_t packet_type;

  // 【新增】flags_extended - 扩展标志位
  // bit0: request_ack - 要求对方必须ACK(重要命令)
  // bit1: is_retransmit - 本包是重传包
  // bit2: burst_mode - 突发模式(连续发送，可延迟ACK)
  // bit3: encrypted - 数据加密(预留)
  // bit4-7: reserved
  uint8_t flags_extended;
  uint8_t reserved[RESERVED_SIZE]; // 预留字段，填充0

} CtrlSignalTypedef;
// --------------------------
// 六轴数据结构（总大小：32字节）--------------------------
typedef struct {
  // 1. 辅助字段（4字节）
  uint16_t pkt_seq;  // 数据包序号
  uint8_t data_flag; // 数据状态标志
  uint8_t sensor_id; // 传感器id

  // 2. 原始寄存器数据（12字节）
  int16_t gyro[3];  // 陀螺仪数据
  int16_t accel[3]; // 加速度计数据

  // 3. 解算后角度数据（12字节）
  float pitch; // 俯仰角
  float roll;  // 横滚角
  float yaw;   // 偏航角

  // 4. 时间戳（4字节）
  uint32_t timestamp; // 系统时间

} IMU45686_DataTypedef;

typedef struct {
  uint16_t version_type;
  uint16_t length;
  uint8_t controller_mac_addr[6]; // ESP32主控的MAC地址，唯一标识ESP32主机
  uint32_t timestamp;
  uint32_t sequence_num;
  uint8_t control_signal = 0x00;
  uint8_t comm_flag = 0x00;
  uint8_t subsensor_num = 0x00;
  uint8_t checksum = 0x00;

  IMU45686_DataTypedef *data_packets;
} BLE_SegmentTypedef;

// 控制信号队列配置
// 发送缓冲区队列（对应STM32的tx_queue）
#define TX_QUEUE_SIZE 32
typedef struct {
  uint8_t data[TX_QUEUE_SIZE][PAYLOAD_SIZE];
  uint32_t seq_num[TX_QUEUE_SIZE];
  uint32_t timestamp[TX_QUEUE_SIZE];
  uint8_t target_id[TX_QUEUE_SIZE]; // 记录目标设备ID
  uint16_t head;
  uint16_t tail;
  uint16_t count;
} TxQueue;

// 控制信号队列配置
#define CTRL_QUEUE_SIZE 16 // 队列最大容量
typedef struct {
  CtrlSignalTypedef buffer[CTRL_QUEUE_SIZE];
  volatile uint8_t head;  // 队头索引
  volatile uint8_t tail;  // 队尾索引
  volatile uint8_t count; // 当前元素数量
} CtrlQueue;

// 设备通信状态机（用于STM32）
typedef enum {
  DEV_STATE_NOT_INITIALIZED = 0, // 未配对
  DEV_STATE_IDLE = 1,            // 空闲（已配对）
  DEV_STATE_HANDSHAKE = 2,       // SYN三次握手阶段
  DEV_STATE_WAIT_CONFIRM = 3,    // 等待主控二次确认（START/RESUME后）
  DEV_STATE_RECORDING = 4,       // 已确认录制
  DEV_STATE_PAUSED = 5,          // 暂停状态
  DEV_STATE_ARMED = 6,           // 准备就绪
} DeviceState;

// ACK等待条件结构体（用于非阻塞等待）
typedef struct {
  uint8_t expected_seq_num;
  uint8_t expected_comm_flag;
  uint8_t expected_ctrl_signal;
  uint32_t timeout_ms;
  uint32_t start_time;
  bool is_active;
  void (*callback)();
  bool use_handshake;       // 是否需要三次握手处理
  uint8_t target_device_id; // 目标设备ID（用于单播）
  // 用于存储结果
  bool received;
  uint8_t received_count;
} AckWaitCondition;

// NAK重传请求结构
typedef struct {
  uint8_t original_seq;   // 原包序列号
  uint8_t target_id;      // 目标设备
  uint8_t retry_count;    // 已重试次数
  uint32_t nak_sent_time; // NAK发送时间
  bool active;
} NakRetransmitReq;

#define CACHE_SIZE 24        // 每个设备缓存的数据包数量
#define SEQ_DIFF_THRESHOLD 2 // 序号差阈值
#define MAX_DEVICES 10

void tx_queue_init(TxQueue *q);
bool tx_queue_put(TxQueue *q, const uint8_t *data, uint32_t seq,
                  uint32_t timestamp, uint8_t target_id);
bool tx_queue_get_by_seq(TxQueue *q, uint32_t seq, uint8_t *out_data,
                         uint32_t *out_timestamp, uint8_t *out_target_id);
void tx_queue_remove_oldest(TxQueue *q);

void ctrl_queue_init(CtrlQueue *queue);
bool ctrl_queue_enqueue(CtrlQueue *queue, const CtrlSignalTypedef *signal);
bool ctrl_queue_dequeue(CtrlQueue *queue, CtrlSignalTypedef *signal);
uint8_t calc_checksum(const CtrlSignalTypedef *signal);

uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info,
                         uint8_t *unicast_addr);
uint8_t boot_sensors(void);
uint8_t reset_sensors(void);
uint8_t start_recoring(void);
uint8_t stop_recoring(void);
uint8_t pause_recording(void);
uint8_t resume_recording(void);
uint8_t calibrate_icm(void);
uint8_t emergency_stop(void);
uint8_t analyze_ble_ctrl(uint8_t *ack_data);
uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp,
                     uint8_t optional_alloc_id);
uint8_t analyze_ack_from_sensor(uint8_t *ack_data);
void sensor_task(void *param);
bool check_device_cache_has_seq(uint8_t device_idx, uint16_t target_seq);
bool get_data_from_cache(uint8_t device_idx, uint16_t target_seq,
                         uint8_t *out_data);

void print_rf_packet(const uint8_t *signal);
uint8_t send_final_command(uint8_t ctrl_signal, const char *msg);

bool register_ack_waiter(uint8_t device_idx, uint8_t expected_seq,
                         uint8_t expected_comm_flag,
                         uint8_t expected_ctrl_signal, uint32_t timeout_ms,
                         void (*callback)(), bool use_handshake);
void cancel_ack_waiter(uint8_t device_idx);
void ack_processor_task(void *param);
void nak_handler_task(void *param);
void check_ack_timeouts();

#endif // _COMM_TYPEDEF_HPP_