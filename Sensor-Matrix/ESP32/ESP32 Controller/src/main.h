/*
  ESP32-P4 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-P4 Microcontroller (Waveshare ESP32-P4-WIFI6)

        Version 2.3.0, 260603

        main.h

  Copyright (c) 2025-2026 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef MAIN_H
#define MAIN_H

#include "Si24R1.h"
#include "common.h"
#include "control.h"
#include <Arduino.h>

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include <assert.h>

#include <cstddef>
#include <cstdint>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

// 设备状态机定义
typedef enum {
    ESP32_STATE_NOT_INITIALIZED = 0, // ESP32尚未初始化，也未与设备建立连接
    ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED = 1, // ESP32连接到设备，但尚未启动
    ESP32_STATE_BEACONING = 2, // ESP32完成启动后的节点发现，正常工作并等待指令
    ESP32_STATE_RECORDING = 3, // ESP32正在录制，转发节点群发来的数据包
    ESP32_STATE_PAUSED = 4, // ESP32暂停录制，可恢复或停止
    ESP32_STATE_DISCONNECTED = 5, // ESP32与设备暂时断连，超时后自动重置
    ESP32_STATE_CALIBRATING = 6, // ESP32正在标正STM32节点群
    ESP32_STATE_ERROR = 255 // ESP32设备发生错误
}MainControllerState;

uint16_t get_active_nodes();
void add_device(uint8_t device_id, uint32_t device_uid_hash);
bool is_device_exist_by_hash(uint32_t uid_hash);
int find_device_index(uint8_t device_id);
void update_device_data(uint8_t device_id, uint16_t seq, uint8_t *data);

uint8_t boot_sensors(void);
void rf_task(void *pvParameters);

#endif
