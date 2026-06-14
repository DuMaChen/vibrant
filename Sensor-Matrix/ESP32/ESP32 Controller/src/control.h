/*
  ESP32-P4 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-P4 Microcontroller (Waveshare ESP32-P4-WIFI6)

        Version 2.3.0, 260603

        control.h

  Copyright (c) 2025-2026 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef _COMM_TYPEDEF_HPP_
#define _COMM_TYPEDEF_HPP_

#include "Si24R1.h"
#include "print.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include <cstdarg>
#include <stdint.h>

#define VERSION_TYPE 0x0007 // 版本号（ESP32-P4 移植）

#define CTRL_SIGNAL_LEN 32 // 控制信号长度

#define PACKET_TYPE_INITIALIZE_DISCOVERY 0x01 // 该包为初始化从机使用的发现包
#define PACKET_TYPE_REQUEST_ID                                                 \
  0x02 // 该包为STM32响应初始化包，提供自己的UID并要求分配ID
#define PACKET_TYPE_ASSIGN_ID 0x04 // 该包为ESP32向STM32节点群广播的ID分配表
#define PACKET_TYPE_BEACON                                                     \
  0x08 // 该包为ESP32定期发送的信标包，STM32只在收到信标后的固定时隙发包
#define PACKET_TYPE_CONTROL 0x10 // 该包为ESP32广播的控制信号包
#define PACKET_TYPE_DATA 0x20    // 该包为IMU数据包
#define PACKET_TYPE_CALIBRATE_SAMPLE                                           \
  0x40 // 该包为STM32发送的校准基准，含准确的四元数

// 控制信号类型，按小端序优先级从高到低
#define CTRL_SIGNAL_EMERGENCY_STOP 0x80 // 紧急停止
#define CTRL_SIGNAL_RESET 0x40          // 复位
#define CTRL_SIGNAL_STOP 0x20           // 停止录制
#define CTRL_SIGNAL_PAUSE 0x10          // 暂停录制
#define CTRL_SIGNAL_RESUME 0x08         // 恢复录制
#define CTRL_SIGNAL_START 0x04          // 开始
#define CTRL_SIGNAL_CALIBRATE 0x02      // 校正
#define CTRL_SIGNAL_SYNC 0x01           // 只是同步包

#define CACHE_SIZE 24        // 每个设备缓存的数据包数量
#define SEQ_DIFF_THRESHOLD 2 // 序号差阈值
#define MAX_DEVICES 15
#define TDMA_SLOT 150 // 默认时隙宽度为150ms

/* 超时 = STM32最大耗时(5500ms) + 网络余量(1500ms) */
#define CALIB_SESSION_TIMEOUT_MS 7000U
#define CALIB_NODE_NOT_RECEIVED 0
#define CALIB_NODE_RECEIVED 1

// 射频信号定义

// === 基础头部 (2字节) ===
typedef struct __attribute__((packed)) {
  uint8_t packet_type;
  uint8_t node_id; // 0表示ESP32广播或未注册节点
} PktHeader_t;

// === 载荷A：注册请求 (30字节，STM32 -> ESP32) ===
typedef struct __attribute__((packed)) {
  uint32_t uid_hash;
  uint8_t battery_level; // 可选：顺便上报电量，实际上STM32无从得知自己的电量
  uint8_t reserved[25];
} Payload_Register_t;

// === 载荷B：分页ID分配 (30字节，ESP32 -> STM32) ===
// 解决问题1：一次最多分配5个节点，允许分多次发送
typedef struct __attribute__((packed)) {
  uint16_t total_nodes;  // 预期/已发现的总节点数
  uint16_t page_index;   // 当前页码 (0, 1, 2...)
  uint8_t count_in_page; // 本包包含的映射数量 (1~5)

  // 映射表 (5 * 5 = 25字节)
  struct __attribute__((packed)) {
    uint32_t uid_hash;
    uint8_t assigned_id;
  } mapping[5];

} Payload_Assign_t;

// === 载荷C：业务控制与同步信标 (30字节，ESP32 -> STM32) ===
typedef struct __attribute__((packed)) {
  uint32_t global_timestamp; // 全局绝对时间
  uint16_t tdma_slot_us;     // 时隙宽度 (如 800)
  uint8_t active_nodes;      // 活跃节点数

  uint8_t current_command; // 当前业务状态
  uint8_t cmd_seq;         // 状态变更序列号 (每次上位机发新命令时 +1)

  uint8_t optional_data[21]; // 保留字段，填充0
} Payload_Control_t;

// === 载荷D：IMU数据 (30字节) ===
typedef struct __attribute__((packed)) {
  uint16_t seq_num; // 数据包序列号
  int16_t accel[3];
  int16_t gyro[3];
  int16_t linear_acc[3];
  int16_t quat[4];
  uint16_t local_time_delta; // 本地时间偏移
} Payload_IMU_t;

// === 32字节射频复合包 ===
typedef struct __attribute__((packed)) {
  PktHeader_t header;
  union {
    Payload_Register_t reg;
    Payload_Assign_t assign;
    Payload_Control_t ctrl;
    Payload_IMU_t imu;
    uint8_t raw[30];
  } payload;
} RF_Packet_t;

typedef struct __attribute__((packed)) {
  uint16_t length;
  uint8_t controller_mac_addr[6]; // ESP32主控的MAC地址，唯一标识ESP32主机
  uint32_t sequence_num;
  uint8_t control_signal = 0x00;
  uint8_t current_nodes;

  struct __attribute__((packed)) {
    uint8_t node_id;
    Payload_IMU_t imu_data;
  } *data_packets;
} BLE_SegmentTypedef;

typedef enum {
  DEVICE_STATE_OK = 0,
  DEVICE_STATE_DISCONNECTED = 1,
  DEVICE_STATE_SUSPENDED = 2,
  DEVICE_STATE_TIMEOUT = 3
} NodeStateFlag;

// 扩展设备信息结构体
typedef struct {
  uint8_t device_id;                 // 设备ID
  uint32_t device_uid_hash;          // 设备UID哈希值
  uint32_t last_seq;                 // 最后接收的序列号
  NodeStateFlag device_state;        // 设备状态
  uint8_t latest_data[PAYLOAD_SIZE]; // 最新数据
} DeviceInfo;

/* 单节点校准结果槽 */
typedef struct {
  uint8_t node_id;
  uint8_t received;    // CALIB_NODE_NOT_RECEIVED / CALIB_NODE_RECEIVED
  Payload_IMU_t frame; // 原样保存STM32发来的imu载荷，含seq_num和quat
} CalibNodeSlot_t;

/* 会话上下文 */
typedef struct {
  bool active;
  uint8_t expected_count;
  uint8_t received_count;
  uint32_t start_ms;
  CalibNodeSlot_t slots[MAX_DEVICES];
} CalibSession_t;

#define HEALTH_REPORT_INTERVAL_MS 6000U // 健康度上报周期
#define HEALTH_EXPECTED_FPS                                                    \
  7U // 预期节点帧率（帧/秒），按TDMA时隙估算
     // 150ms时隙 → 约6~7帧/秒

// 节点统计：丢包率计算所需的滑动窗口快照
// 独立于 DeviceInfo，仅在 rf_task 内部使用
typedef struct {
  uint8_t node_id;
  uint32_t last_seq_snapshot;   // 上次健康度统计时的seq_num
  uint32_t recv_count_snapshot; // 上次统计时累计收帧数
  uint32_t recv_count_total;    // 累计收帧总数（rf_task每收一帧+1）
} NodeStatSnapshot_t;

// 控制信号队列配置
#define CTRL_QUEUE_SIZE 16 // 队列最大容量

template <typename T> struct CtrlQueue {
  T buffer[CTRL_QUEUE_SIZE];
  volatile uint8_t head;
  volatile uint8_t tail;
  volatile uint8_t count;
  SemaphoreHandle_t *mutex;
};

// 初始化队列
template <typename T>
void ctrl_queue_init(CtrlQueue<T> *queue, SemaphoreHandle_t *mutex) {
  memset(queue, 0, sizeof(CtrlQueue<T>));
  queue->mutex = mutex;
}

// 非阻塞入队（队列满则丢弃）
template <typename T>
bool ctrl_queue_enqueue(CtrlQueue<T> *queue, const T *item) {
  xSemaphoreTake(*(queue->mutex), portMAX_DELAY);
  if (queue->count >= CTRL_QUEUE_SIZE) {
    xSemaphoreGive(*(queue->mutex));
    safe_println("Queue full, dropping item");
    return false;
  }
  queue->buffer[queue->tail] = *item;
  queue->tail = (queue->tail + 1) % CTRL_QUEUE_SIZE;
  queue->count++;
  xSemaphoreGive(*(queue->mutex));
  return true;
}

// 非阻塞出队（队列为空则返回false）
template <typename T> bool ctrl_queue_dequeue(CtrlQueue<T> *queue, T *item) {
  xSemaphoreTake(*(queue->mutex), portMAX_DELAY);
  if (queue->count == 0) {
    xSemaphoreGive(*(queue->mutex));
    return false;
  }
  *item = queue->buffer[queue->head];
  queue->head = (queue->head + 1) % CTRL_QUEUE_SIZE;
  queue->count--;
  xSemaphoreGive(*(queue->mutex));
  return true;
}

void broadcast_beacon_packet(RF_Packet_t *beacon_pkt);
uint8_t prepare_beacons(uint8_t packet_type, const char *extra_info,
                        void *optional_data);

uint8_t reset_sensors(void);
uint8_t start_recording(void);
uint8_t stop_recording(void);
uint8_t pause_recording(void);
uint8_t resume_recording(void);
uint8_t calibrate_icm(void);
uint8_t emergency_stop(void);
uint8_t common_beacon(void);

void calib_session_on_recv(uint8_t node_id, const Payload_IMU_t *imu);
void calib_session_finalize(bool is_timeout);
void health_stats_reset(void);
void health_stats_on_recv(uint8_t node_id, uint32_t seq_num);

#endif // _COMM_TYPEDEF_HPP_