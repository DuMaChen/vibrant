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
    BleStatusPkt_t ack_data;
    memset(&ack_data, 0, sizeof(ack_data));
    ack_data.payload.ack.ack_cmd_seq = latest_ble_signal.cmd_seq + 1;
    ack_data.payload.ack.ack_cmd_type = latest_ble_signal.cmd_type;
    ack_data.payload.ack.result_code = 1; // 失败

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

uint8_t send_imu_data() {
  if (current_state != ESP32_STATE_DISCONNECTED &&
      current_state != ESP32_STATE_NOT_INITIALIZED) {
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

    pStatusCharacteristic->setValue(data, sizeof(data_pkt));
    pStatusCharacteristic->notify();
    delay(10); // 给BLE一点处理时间
    return 1;  // 成功
  }
  return 0; // 失败
}

// 解析BLE指令
uint8_t analyze_ble_ctrl(BleControlPkt_t *ctrlPkt) {

  safe_println("[BLESignal]");
  safe_printf("SEQ: %d\n", ctrlPkt->cmd_seq);

  memcpy(&latest_ble_signal, ctrlPkt,
         sizeof(*ctrlPkt)); // 更新最新收到的BLE控制信号
  uint8_t result = -1;      // 默认解析失败
  switch (ctrlPkt->cmd_type) {
  case CTRL_SIGNAL_EMERGENCY_STOP:
    safe_println("EmerSTOP Recv");
    result = emergency_stop();
    break;
  case CTRL_SIGNAL_RESET:
    safe_println("RESET Recv");
    result = boot_sensors();
    break;
  case CTRL_SIGNAL_STOP:
    safe_println("STOP Recv");
    if (current_state == ESP32_STATE_RECORDING ||
        current_state == ESP32_STATE_PAUSED) {
      result = stop_recording();
    } else {
      safe_println("ERR: Cannot Stop while not in recording");
      result = -1;
    }
    break;
  case CTRL_SIGNAL_PAUSE:
    safe_println("PAUSE Recv");
    if (current_state == ESP32_STATE_RECORDING) {
      result = pause_recording();
    } else {
      safe_println("ERR: Cannot Pause while not recording");
      result = -1;
    }
    break;
  case CTRL_SIGNAL_START:
    safe_println("START Recv");
    if (current_state == ESP32_STATE_BEACONING) {
      result = start_recording();
    } else {
      safe_println("ERR: Cannot Start while already recording");
      result = -1;
    }
    break;
  default:
    break;
  }

  if (result == 0) {
    send_ble_ack(); // 发送BLE ACK
  } else {
    send_ble_nak(); // 发送BLE NAK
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