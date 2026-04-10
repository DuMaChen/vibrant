/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 2.0.1, 260410

        control.cpp

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "control.h"
#include <Arduino.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

extern SemaphoreHandle_t g_txqueue_mutex;
extern SemaphoreHandle_t g_rxqueue_mutex;
extern CtrlQueue g_tx_queue; // ESP32发送缓冲区
extern CtrlQueue g_rx_queue; // ESP32接收缓冲区

extern uint32_t current_seq;

extern uint16_t get_active_nodes();

// 初始化队列
void ctrl_queue_init(CtrlQueue *queue) { memset(queue, 0, sizeof(CtrlQueue)); }

// 非阻塞入队（队列满则丢弃）
bool ctrl_queue_enqueue(CtrlQueue *queue, SemaphoreHandle_t *mutex,
                        const RF_Packet_t *signal) {
  xSemaphoreTake(*mutex, portMAX_DELAY);
  if (queue->count >= CTRL_QUEUE_SIZE) {
    xSemaphoreGive(*mutex);
    safe_println("Control queue full, dropping packet");
    return false;
  }
  queue->buffer[queue->tail] = *signal;
  queue->tail = (queue->tail + 1) % CTRL_QUEUE_SIZE;
  queue->count++;
  xSemaphoreGive(*mutex);
  return true;
}

// 非阻塞出队（队列为空则返回false）
bool ctrl_queue_dequeue(CtrlQueue *queue, SemaphoreHandle_t *mutex,
                        RF_Packet_t *signal) {
  xSemaphoreTake(*mutex, portMAX_DELAY);
  if (queue->count == 0) {
    xSemaphoreGive(*mutex);
    return false;
  }
  *signal = queue->buffer[queue->head];
  queue->head = (queue->head + 1) % CTRL_QUEUE_SIZE;
  queue->count--;
  xSemaphoreGive(*mutex);
  return true;
}

// 打印32字节的数据包，辅助方法
void print_rf_packet(const uint8_t *signal) {
  xSemaphoreTake(g_txqueue_mutex, portMAX_DELAY);
  for (int i = 0; i < PAYLOAD_SIZE; i++) {
    safe_println("%02X ", signal[i]);
  }
  // 加上换行便于阅读
  xSemaphoreGive(g_txqueue_mutex);
}

uint8_t prepare_beacons(uint8_t packet_type, const char *extra_info = NULL,
                        void *optional_data = NULL) {
  RF_Packet_t beacon_signal;
  memset(&beacon_signal, 0, sizeof(beacon_signal)); // 先整体清零
  beacon_signal.header.packet_type = packet_type;
  beacon_signal.header.node_id = 0xFE;

  // 根据包类型，填充可选数据
  switch (packet_type) {
  case PACKET_TYPE_ASSIGN_ID:
    if (optional_data != NULL) {
      beacon_signal.payload.reg = *((Payload_Register_t *)optional_data);
    } else {
      return 1;
    }
    break;
  case PACKET_TYPE_CONTROL:
    if (optional_data != NULL) {
      Payload_Control_t *ctrl_payload = (Payload_Control_t *)optional_data;
      ctrl_payload->tdma_slot_us = TDMA_SLOT;
      ctrl_payload->active_nodes = get_active_nodes();
      ctrl_payload->cmd_seq = current_seq++;
      ctrl_payload->global_timestamp = micros();
      beacon_signal.payload.ctrl = *((Payload_Control_t *)optional_data);

      safe_println("Control Beacon [%d]: %s Armed", current_seq, extra_info);
    } else {
      return 1;
    }
    break;
  case PACKET_TYPE_BEACON:
    if (optional_data != NULL) {
      Payload_Control_t *ctrl_payload = (Payload_Control_t *)optional_data;
      ctrl_payload->tdma_slot_us = TDMA_SLOT;
      ctrl_payload->active_nodes = get_active_nodes();
      ctrl_payload->cmd_seq = current_seq++;
      ctrl_payload->global_timestamp = micros();
      beacon_signal.payload.ctrl = *((Payload_Control_t *)optional_data);

      safe_println("Common Beacon [%d]: %s Armed", current_seq, extra_info);
    } else {
      return 1;
    }
    break;
  default:
    break;
  }

  ctrl_queue_enqueue(&g_tx_queue, &g_txqueue_mutex, &beacon_signal);
  return 0;
}

void broadcast_beacon_packet(RF_Packet_t *beacon_pkt) {
  SI24R1_TX_Mode();
  SI24R1_TxPacket((uint8_t *)beacon_pkt);
  SI24R1_RX_Mode();
}

uint8_t reset_sensors(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_RESET;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Reset Nodes", (void *)&signal);
}

uint8_t start_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_START;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Start Nodes", (void *)&signal);
}

uint8_t stop_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_STOP;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Stop Nodes", (void *)&signal);
}

uint8_t pause_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_PAUSE;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Pause Nodes", (void *)&signal);
}

uint8_t resume_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_RESUME;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Resume Nodes", (void *)&signal);
}

uint8_t calibrate_icm(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_CALIBRATE;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Calibrate Nodes",
                         (void *)&signal);
}

uint8_t emergency_stop(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_EMERGENCY_STOP;

  return prepare_beacons(PACKET_TYPE_CONTROL, "EMERGENCY STOP Nodes",
                         (void *)&signal);
}

uint8_t common_beacon(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_SYNC;

  return prepare_beacons(PACKET_TYPE_BEACON, "Start Beaconing",
                         (void *)&signal);
}
