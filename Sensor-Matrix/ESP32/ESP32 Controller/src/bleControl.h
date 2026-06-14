/*
  ESP32-P4 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-P4 Microcontroller (Waveshare ESP32-P4-WIFI6)
  BLE via ESP32-C6 co-processor (SDIO)

        Version 2.3.0, 260603

        bleControl.h

  Copyright (c) 2026 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef BLE_CONTROL_H_
#define BLE_CONTROL_H_

#include "control.h"
#include "main.h"
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <cstdint>
#include <esp_mac.h> // 包含 MAC 相关 API


#pragma pack(push, 1) // 强制 1 字节对齐，防止内存空洞破坏 BLE 传输

// Control Char 载荷 (Flutter -> ESP32)
// Write / Write Without Response
typedef struct {
  uint8_t cmd_type;      // 指令类型 (与射频的控制信号相同)
  uint8_t cmd_seq;       // 指令序列号 (每次下发加1，用于让 ESP32 回复 ACK)
  uint32_t flutter_time; // Flutter端的时间戳(可选，用于ESP32对齐手机绝对时间)
  uint8_t params[4]; // 预留参数 (如：指定某个节点进行单独陀螺仪校准的节点ID)
} BleControlPkt_t;

// Status Char 载荷 (ESP32 -> Flutter)
// Notify (分为 ACK包 和 周期状态包)
typedef enum {
  BLE_NOTIFY_ACK = 0x01,   // 针对控制指令的答复
  BLE_NOTIFY_STATUS = 0x02 // 周期性(如1Hz)的健康上报
} BleStatusType_e;

// 2.1 ACK 子包
typedef struct {
  uint8_t ack_cmd_type; // 正在确认的指令类型
  uint8_t ack_cmd_seq;  // 对应的序列号
  uint8_t result_code;  // 0:成功, 1:失败, 2:状态冲突
} BleAckData_t;

// 2.2 节点健康度单元 (每个节点 3 字节)
typedef struct {
  uint8_t node_id;     // 节点 ID
  uint8_t battery;     // 电量 0-100，暂时全填100
  uint8_t packet_loss; // 过去1秒内的丢包率 (0-100%) 或 RSSI 信号强度，暂时填0
} NodeHealth_t;

// 2.3 周期状态子包 (比如每隔1秒由ESP32主动推给Flutter)
typedef struct {
  MainControllerState sys_state; // 当前系统状态 (参见MainControllerState)
  uint8_t active_nodes;          // 当前在线节点总数
  // 支持最多 15 个节点的状态上报 (总计 45 字节)
  NodeHealth_t nodes[15];
} BleHealthData_t;

// Status 特征的主结构体
typedef struct {
  uint8_t type; // 填 BleStatusType_e
  union {
    BleAckData_t ack;
    BleHealthData_t health;
  } payload;
} BleStatusPkt_t;

// Data Stream Char 载荷 (ESP32 -> Flutter)
// Notify (高频触发)

// 单个 IMU 数据帧 , 31B
typedef struct {
  uint8_t node_id;
  Payload_IMU_t imu_data; // IMU数据
} ImuDataFrame_t;

// 假设 BLE MTU 协商到了 247 字节，最大载荷约 244 字节。
// 244 / 31 = 7.8 -> 我们一个 BLE 包最多可以塞入 7 帧 IMU 数据
#define MAX_FRAMES_PER_BLE_PKT 7

// Data Stream 特征的主结构体 (最大 1 + 7*31 = 218 字节)
typedef struct {
  uint8_t frame_count; // 本次 Notify 包含多少个 IMU 帧 (1~7)
  ImuDataFrame_t frames[MAX_FRAMES_PER_BLE_PKT];
} BleDataStreamPkt_t;

/* STM32校准帧 seq_num 标志位（与STM32端约定一致） */
#define CALIB_FRAME_SUCCESS 0x4000U

#pragma pack(pop)

bool check_charactristic(BLECharacteristic *ch);
uint8_t send_ble_ack();
uint8_t send_ble_nak();
uint8_t send_health_status(uint32_t delta_ms);
uint8_t analyze_ble_ctrl(BleControlPkt_t *ctrlPkt);
uint8_t send_imu_data();

void get_ble_mac(uint8_t *mac_dest);

#endif // bleControl.h