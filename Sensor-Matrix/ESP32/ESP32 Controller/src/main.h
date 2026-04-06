#ifndef MAIN_H
#define MAIN_H

#include "Si24R1.h"
#include "common.h"
#include "control.h"
#include <Arduino.h>
#include <esp_mac.h> // 包含 MAC 相关 API

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <assert.h>

#include <cstddef>
#include <cstdint>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

// static_assert(PAYLOAD_SIZE == sizeof(CtrlSignalTypedef),
//               "PAYLOAD_SIZE must match CtrlSignalTypedef size!");

// 事件标志定义
#define BOOT_SENSORS_EVENT (1 << 0)

uint16_t get_active_nodes();
void add_device(uint8_t device_id);
int find_device_index(uint8_t device_id);
void update_device_data(uint8_t device_id, uint16_t seq, uint8_t *data);

#endif
