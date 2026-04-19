/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 2.0.1, 260410

        bleControl.cpp

  Copyright (c) 2026 Vibrant Motion, the Project. All rights reserved.
*/

#include "bleControl.h"
#include "control.h"
#include "main.h"
#include "print.h"
#include <Arduino.h>

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

extern MainControllerState current_state;

extern BLECharacteristic *pControlCharacteristic;
extern BLECharacteristic *pStatusCharacteristic;
extern BLECharacteristic *pDataStreamCharacteristic;

extern BleControlPkt_t latest_ble_signal;
extern CtrlQueue<ImuDataFrame_t> g_imu_data_queue; // IMU数据缓冲区

extern volatile bool has_pending_ble_cmd;
extern volatile uint8_t pending_cmd_type;
extern QueueHandle_t rf_cmd_queue;

// 通过Status特征，发送BLE ACK
uint8_t send_ble_ack() {
  if (current_state != ESP32_STATE_DISCONNECTED &&
      current_state != ESP32_STATE_NOT_INITIALIZED) {
    BleStatusPkt_t ack_data;
    memset(&ack_data, 0, sizeof(ack_data));
    ack_data.payload.ack.ack_cmd_seq = latest_ble_signal.cmd_seq + 1;
    ack_data.payload.ack.ack_cmd_type = latest_ble_signal.cmd_type;
    ack_data.payload.ack.result_code = 0; // 成功

    ack_data.type = BLE_NOTIFY_ACK;

    uint8_t data[sizeof(BleAckData_t)];
    memcpy(data, &ack_data, sizeof(BleAckData_t));

    pStatusCharacteristic->setValue(data, sizeof(BleAckData_t));
    pStatusCharacteristic->notify();
    delay(10); // 给BLE一点处理时间
    return 1;  // 成功
  }
  return 0; // 失败
}

// 通过Status特征，发送BLE NAK
uint8_t send_ble_nak() {
  if (current_state != ESP32_STATE_DISCONNECTED &&
      current_state != ESP32_STATE_NOT_INITIALIZED) {

    // 【关键修复】：安全提取 BLE2902 描述符并检查 Notify 开关
    BLEDescriptor *pDesc =
        pStatusCharacteristic->getDescriptorByUUID(BLEUUID((uint16_t)0x2902));
    if (pDesc != nullptr) {
      BLE2902 *p2902 = (BLE2902 *)pDesc;
      if (!p2902->getNotifications()) {
        safe_println(
            "Status CHAR was not subscribed by Flutter yet. Dropping NAK.");
        return 0; // 静默失败，防止底层报错
      }
    } else {
      return 0; // 连描述符都没找到，直接退出
    }
    BleStatusPkt_t ack_data;
    memset(&ack_data, 0, sizeof(ack_data));
    ack_data.payload.ack.ack_cmd_seq = latest_ble_signal.cmd_seq + 1;
    ack_data.payload.ack.ack_cmd_type = latest_ble_signal.cmd_type;
    ack_data.payload.ack.result_code = 1; // 失败

    ack_data.type = BLE_NOTIFY_ACK;

    uint8_t data[sizeof(BleStatusPkt_t)];
    memcpy(data, &ack_data, sizeof(BleStatusPkt_t));

    pStatusCharacteristic->setValue(data, sizeof(BleStatusPkt_t));
    pStatusCharacteristic->notify();
    delay(10); // 给BLE一点处理时间
    return 1;  // 成功
  }
  return 0; // 失败
}

uint8_t send_imu_data() {
  if (current_state == ESP32_STATE_RECORDING) {
    BleDataStreamPkt_t data_pkt;
    memset(&data_pkt, 0, sizeof(data_pkt));

    auto count = g_imu_data_queue.count;
    if (count > 0) {
      data_pkt.frame_count = count;
      ImuDataFrame_t imu_data;
      int i = 0;
      while (ctrl_queue_dequeue(&g_imu_data_queue, &imu_data)) {
        data_pkt.frames[i++] = imu_data;
      }
    }

    uint8_t data[sizeof(data_pkt)];
    memcpy(data, &data_pkt, sizeof(data_pkt));

    pDataStreamCharacteristic->setValue(data, sizeof(data_pkt));
    pDataStreamCharacteristic->notify();
    delay(10); // 给BLE一点处理时间
    return 1;  // 成功
  }
  return 0; // 失败
}

// 解析BLE指令
uint8_t analyze_ble_ctrl(BleControlPkt_t *ctrlPkt) {

  // safe_println("[BLE]");
  // safe_printf("SEQ: %d\n", ctrlPkt->cmd_seq);

  memcpy(&latest_ble_signal, ctrlPkt,
         sizeof(*ctrlPkt)); // 更新最新收到的BLE控制信号
  uint8_t result = -1;      // 默认解析失败
                       // 1. 纯逻辑判断 (极速执行)
  switch (ctrlPkt->cmd_type) {
  case CTRL_SIGNAL_EMERGENCY_STOP:
  case CTRL_SIGNAL_RESET:
    // 急停和复位不需要前置状态校验
    break;

  case CTRL_SIGNAL_STOP:
    if (current_state != ESP32_STATE_RECORDING &&
        current_state != ESP32_STATE_PAUSED) {
      safe_println("ERR: Cannot Stop while not in recording/paused");
      result = -1;
    }
    break;

  case CTRL_SIGNAL_PAUSE:
    if (current_state != ESP32_STATE_RECORDING) {
      safe_println("ERR: Cannot Pause while not recording");
      result = -1;
    }
    break;

  case CTRL_SIGNAL_START:
    if (current_state != ESP32_STATE_BEACONING) {
      safe_println("ERR: Cannot Start while already recording");
      result = -1;
    }
    break;

  default:
    result = -1;
    break;
  }

  // 2. 根据验证结果立刻发送 ACK/NAK
  if (result >= 0) {
    send_ble_ack();

    // 【核心修复】：验证通过后，将指令挂起，通知 loop() 去干脏活累活
    pending_cmd_type = ctrlPkt->cmd_type;
    has_pending_ble_cmd = true;
    uint8_t cmd_to_send = ctrlPkt->cmd_type;
    xQueueSend(rf_cmd_queue, &cmd_to_send, 0); 
  } else {
    send_ble_nak();
  }

  return result;
}

/**
 * 获取本机蓝牙 MAC 地址 (6字节)
 * @param mac_dest 存储 MAC 地址的数组指针 (至少 6 字节)
 */
void get_ble_mac(uint8_t *mac_dest) {
  // ESP_MAC_BT 表示获取蓝牙模块的专用 MAC 地址
  esp_err_t ret = esp_read_mac(mac_dest, ESP_MAC_BT);

  if (ret != ESP_OK) {
    safe_println("Get MAC address failed");
    memset(mac_dest, 0, 6);
  }
}