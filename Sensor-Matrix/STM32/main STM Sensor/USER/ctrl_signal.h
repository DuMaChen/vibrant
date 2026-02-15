/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
	ctrl_signal.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef __CTRL_SIGNAL_H__
#define __CTRL_SIGNAL_H__

#include <stdint.h>

#define CTRL_SIGNAL_LEN 32
#define VERSION_TYPE 0x0100 // 版本号: 主控版本号为1.0.0，低8位为信号类型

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

#define RESERVED_SIZE 11

// 控制信号数据结构（32字节）
typedef struct __attribute__((packed)) {
  // 上位机ID (0-255)
  // 注: 上位机ID中0xfe唯一确定发送者为主控
  uint8_t main_id;
  uint8_t target_id; // 目标ID (0-255)
  // 版本号(高8位)+信号类型(低8位)（2字节）→ 累计4字节
  // 版本号: 主控版本号，本机的主控版本号见之前定义
  uint16_t version_type;
  uint32_t sequence_num; // 序列号 (0-4294967295)
  uint32_t timestamp;    // 时间戳 (单位: 微秒)
  // 控制信号:
  // 0x80: 紧急停止
  // 0x40: 复位
  // 0x20: 停止录制
  // 0x10: 暂停录制
  // 0x08: 恢复录制
  // 0x04: 开始
  // 0x02: 校准ICM陀螺仪，仅在PAUSE、STOP状态下有效
  // 0x01: 时间戳同步
  uint8_t control_signal;
  // 通信标志，仿照TCP:
  // 0x01: SYN同步
  // 0x02: ACK确认
  // 0x04: URG紧急数据
  // 0x08: RST重置连接
  // 0x10: FIN结束连接
  // 0x20: PSH推送
  // 0x40: TIMEOUT超时
  // 0x80: Reserved保留
  uint8_t comm_flag;
  uint8_t checksum; // 校验和: 前31字节累加和低8位
  uint8_t alloc_id; // 用于分配ID
	uint8_t unicast_addr[5];       // 协商的单播接收地址(5字节，如{0x34,0x43,0x10,0x10,0x00})
  uint8_t reserved[RESERVED_SIZE]; // 预留字段，填充0
} CtrlSignalTypedef;
static uint8_t last_target_id = 0;     // 上次发送的目标ID

uint8_t calc_checksum(const CtrlSignalTypedef *signal);
uint8_t time_sync(uint32_t host_timestamp_us);
uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal,
                         const char *extra_info);
uint8_t send_ack(uint32_t *last_seq_num, uint8_t target_id, uint8_t comm_flag,
                 uint8_t control_signal, const char *extra_info);
uint8_t analyze_control_signal(const uint8_t *data, uint16_t len);
uint8_t handshake_for_control_signal(const CtrlSignalTypedef *ctrl_signal,
                                     uint8_t ctrl_flag, const char *msg);

#endif /* __CTRL_SIGNAL_H__ */