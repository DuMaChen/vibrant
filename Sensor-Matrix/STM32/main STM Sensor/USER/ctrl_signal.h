/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller

        Version 1.2.2, 260227

        ctrl_signal.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef __CTRL_SIGNAL_H__
#define __CTRL_SIGNAL_H__

#include <stdint.h>

#define CTRL_SIGNAL_LEN 32
#define VERSION_TYPE 0x0101 // 版本

#define TARGET_BROADCAST 0xff // 广播地址

#define COMM_FLAG_SYN 0x01     // 同步
#define COMM_FLAG_ACK 0x02     // 确认
#define COMM_FLAG_URG 0x04     // 紧急数据
#define COMM_FLAG_RST 0x08     // 重置连接
#define COMM_FLAG_FIN 0x10     // 结束连接
#define COMM_FLAG_PSH 0x20     // 推送
#define COMM_FLAG_TIMEOUT 0x40 // 超时
#define COMM_FLAG_ERROR 0x80   // 通信错误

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

#define PACKET_TYPE_CONTROL 0x01    // 该包为正常控制信号
#define PACKET_TYPE_HANDSHAKES 0x02 // 该包使用ack_processor提供的三次握手
#define PACKET_TYPE_NAK_RETRANSMIT_REQUEST 0x04  // 该包为NAK重传请求
#define PACKET_TYPE_NAK_RETRANSMIT_RESPONSE 0x08 // 该包为NAK重传响应
#define PACKET_TYPE_KEEP_ALIVE 0x10              // 该包为定期保活包
#define PACKET_TYPE_INITIALIZE                                                 \
  0x20 // 该包为初始化从机使用的三次握手包，不使用ack_processor

#define FLAG_EXTENDED_EMPTY 0x00 // 该包不是扩展包，无有效数据
#define FLAG_VALID_SIGNAL 0x01   // 该包含有效信号数据，应该由STM32相应
#define FLAG_IS_RETRANSMIT 0x02  // 该包是重传包
#define FLAG_BURST_MODE 0x04     // 该包为突发模式
#define FLAG_ENCRYPTED 0x08      // 该包为加密数据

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
  // packet_type - 区分包类型，避免依赖位域判断
  // 0x00: 普通控制包
  // 0x01: 数据包(IMU数据，但实际IMU是另一结构，这里保留)
  // 0x02: NAK重传请求
  // 0x04: NAK响应(重传的数据)
  // 0x08: 心跳/保活
  uint8_t packet_type;

  // flags_extended - 扩展标志位
  // bit0: request_ack - 要求对方必须ACK(重要命令)
  // bit1: is_retransmit - 本包是重传包
  // bit2: burst_mode - 突发模式(连续发送，可延迟ACK)
  // bit3: encrypted - 数据加密(预留)
  // bit4-7: reserved
  uint8_t flags_extended;
  uint8_t reserved[RESERVED_SIZE]; // 预留字段，填充0

} CtrlSignalTypedef;

typedef enum {
  NAK_STATUS_IDLE = 0,      // 无NAK等待
  NAK_STATUS_WAITING = 1,   // 正在等待重传
  NAK_STATUS_SUCCESS = 2,   // 重传成功
  NAK_STATUS_FAILED = 3,    // 重传失败
} NakStatus;

#define NAK_MAX_RETRY_COUNT 4

static uint8_t last_target_id = 0; // 上次发送的目标ID

uint8_t calc_checksum(const CtrlSignalTypedef *signal);
uint8_t time_sync(uint32_t host_timestamp_us);
uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info,
                         uint8_t packet_type, uint8_t flag_extended);
uint8_t send_ack(uint32_t *last_seq_num, uint8_t target_id, uint8_t comm_flag,
                 uint8_t control_signal, const char *extra_info,
                 uint8_t packet_type, uint8_t flag_extended);
uint8_t analyze_control_signal(const uint8_t *data, uint16_t len);
uint8_t handshake_for_control_signal(const CtrlSignalTypedef *ctrl_signal,
                                     uint8_t ctrl_flag, const char *msg);
uint8_t nak_retransmit_request(uint32_t acknowledged_seq);
uint8_t nak_retransmit_response(uint32_t acknowledged_seq);
uint8_t send_keepalive();

#endif /* __CTRL_SIGNAL_H__ */