/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 1.2.2, 260227 

        control.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef _COMM_TYPEDEF_HPP_
#define _COMM_TYPEDEF_HPP_

#include "Si24R1.h"
#include "freertos/event_groups.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdint.h>
#include <cstdarg>

#define CONTROLLER_ID 0xFE

#define VERSION_TYPE 0x0101 // 版本号

#define CTRL_SIGNAL_LEN 32 // 控制信号长度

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

#define RESERVED_SIZE 4 // 控制信号保留字段字节大小

#define ICM_RAW_DATA_VALID 0xF1     // 原始数据有效数据标志
#define ICM_YAWPITCHROLL_VALID 0xF2 // 解算后角度数据有效数据标志
#define ICM_TIME_VALID 0xF4         // 时间戳有效数据标志
#define ICM_DATA_RESERVED 0xF8      // 保留标志

#define PACKET_TYPE_CONTROL 0x01  // 该包为正常控制信号
#define PACKET_TYPE_HANDSHAKES 0x02 // 该包使用ack_processor提供的三次握手
#define PACKET_TYPE_NAK_RETRANSMIT_REQUEST 0x04 // 该包为NAK重传请求
#define PACKET_TYPE_NAK_RETRANSMIT_RESPONSE 0x08 // 该包为NAK重传响应
#define PACKET_TYPE_KEEP_ALIVE 0x10 // 该包为定期保活包
#define PACKET_TYPE_INITIALIZE 0x20 // 该包为初始化从机使用的三次握手包，不使用ack_processor

#define FLAG_EXTENDED_EMPTY 0x00 // 该包不是扩展包，无有效数据
#define FLAG_VALID_SIGNAL 0x01   // 该包含有效信号数据，应该由STM32相应
#define FLAG_IS_RETRANSMIT 0x02 // 该包是重传包
#define FLAG_BURST_MODE 0x04     // 该包为突发模式
#define FLAG_ENCRYPTED 0x08 // 该包为加密数据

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

  // ACK确认序列号 - 用于NAK时指明"我收到了/没收到哪一包"
  // 正常ACK: 填入收到的包的sequence_num
  // NAK: 填入期望收到但未收到的sequence_num
  uint32_t acknowledged_seq;

  // TTL - 生存时间，也用于重传计数
  // 初始值: 5 (最大重传次数)
  // 每重传一次减1，到0则放弃
  uint8_t ttl;

  // === 扩展标志与预留 (2字节) ===
  // packet_type - 区分包类型，1B
  uint8_t packet_type;
  // 扩展标记位 1B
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

typedef struct __attribute__((packed)){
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
// 发送缓冲区队列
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

  // 【新增】事件组同步相关字段
  EventGroupHandle_t event_group; // 指向调用者创建的事件组
  EventBits_t event_bit;          // 该设备对应的事件位（如 (1 << 0) 表示设备0）

  // 【新增】结果统计
  bool received;            // 是否收到ACK
  uint8_t received_count;   // 收到ACK计数
  bool handshake_completed; // 三次握手是否完成
  bool timed_out;           // 是否超时（用于区分正常完成和超时完成）
} AckWaitCondition;

// 【新增】ACK等待结果结构体（用于返回结果）
typedef struct {
  uint8_t success_count; // 成功完成三次握手的设备数
  uint8_t timeout_count; // 超时的设备数
  uint32_t elapsed_ms;   // 实际耗时
} AckWaitResult;

// NAK重传原因枚举
typedef enum {
  NAK_TX_TIMEOUT = 0,     // ESP32端发送超时，自身重传未发出的包
  NAK_RX_TIMEOUT = 1,     // STM32端接收超时，要求从机重传未接收到包
} NakReason;

// NAK重传请求结构
typedef struct {
  uint32_t original_seq;  // 原包序列号
  uint8_t target_id;      // 目标设备
  uint8_t retry_count;    // 已重试次数
  uint32_t nak_sent_time; // NAK发送时间
  NakReason nak_reason;   // NAK重传原因
  bool active;
} NakRetransmitReq;

#define CACHE_SIZE 24        // 每个设备缓存的数据包数量
#define SEQ_DIFF_THRESHOLD 2 // 序号差阈值
#define MAX_DEVICES 10
#define MAX_ACK_WAIT_MS 2000

extern SemaphoreHandle_t g_print_mutex;

void safe_print(const char *str);
void safe_print(int n);
void safe_println();
void safe_println(int n);
// void safe_println(const char *str);
void safe_println(const char *format, ...);
void safe_printf(const char *format, ...);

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
                         uint8_t packet_type, uint8_t flags_extended,
                         uint8_t *unicast_addr);
uint8_t boot_sensors(void);
uint8_t reset_sensors(void);
uint8_t start_recoring(void);
uint8_t stop_recoring(void);
uint8_t pause_recording(void);
uint8_t resume_recording(void);
uint8_t calibrate_icm(void);
uint8_t emergency_stop(void);

// 不使用三次握手的控制信号通用发送程序
uint8_t control_signal_send(CtrlSignalTypedef *ctrl_signal, const char *msg);
// 使用三次握手的控制信号通用发送程序
uint8_t control_signal_with_handshakes_send(CtrlSignalTypedef *ctrl_signal,
                                            const char *msg);
                                        
uint8_t analyze_ble_ctrl(uint8_t *ack_data);
uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp,
                     uint8_t optional_alloc_id);

void boot_sensor_task(void *param);
bool check_device_cache_has_seq(uint8_t device_idx, uint16_t target_seq);
bool get_data_from_cache(uint8_t device_idx, uint16_t target_seq,
                         uint8_t *out_data);

void print_rf_packet(const uint8_t *signal);
uint8_t send_final_command(uint8_t ctrl_signal, const char *msg);

bool register_ack_waiter(uint8_t device_idx, uint8_t expected_seq,
                         uint8_t expected_comm_flag,
                         uint8_t expected_ctrl_signal, uint32_t timeout_ms,
                         void (*callback)(), bool use_handshake,
                         EventGroupHandle_t event_group, EventBits_t event_bit);
void cancel_ack_waiter(uint8_t device_idx);
void ack_processor_task(void *param);
void nak_handler_task(void *param);
void check_ack_timeouts();
AckWaitResult wait_for_all_acks(EventGroupHandle_t event_group,
                                uint8_t expected_device_count,
                                uint32_t timeout_ms);

#endif // _COMM_TYPEDEF_HPP_