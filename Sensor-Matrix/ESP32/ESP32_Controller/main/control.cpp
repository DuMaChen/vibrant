/*
  ESP32-P4 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-P4 Microcontroller (Waveshare ESP32-P4-WIFI6)

        Version 2.3.0, 260603

        control.cpp

  Copyright (c) 2025-2026 Vibrant Motion, the Project. All rights reserved.
*/

#include "control.h"
#include "main.h"
#include "esp_timer.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>

extern SemaphoreHandle_t g_txqueue_mutex;
extern SemaphoreHandle_t g_rxqueue_mutex;
extern CtrlQueue<RF_Packet_t> g_tx_queue; // ESP32发送缓冲区
extern CtrlQueue<RF_Packet_t> g_rx_queue; // ESP32接收缓冲区

extern uint32_t current_seq;
extern MainControllerState current_state;
extern std::vector<DeviceInfo> connected_devices;

extern uint16_t get_active_nodes();
extern void calib_flush_to_ble(void);

CalibSession_t g_calib = {0};

NodeStatSnapshot_t g_node_stats[MAX_DEVICES];
uint8_t g_node_stats_count = 0;

uint32_t g_last_health_report_ms = 0;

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
      return 0;
    }
    break;
  case PACKET_TYPE_CONTROL:
    if (optional_data != NULL) {
      Payload_Control_t *ctrl_payload = (Payload_Control_t *)optional_data;
      ctrl_payload->tdma_slot_us = TDMA_SLOT;
      ctrl_payload->active_nodes = get_active_nodes();
      ctrl_payload->cmd_seq = current_seq++;
      ctrl_payload->global_timestamp = (uint32_t)esp_timer_get_time();
      beacon_signal.payload.ctrl = *((Payload_Control_t *)optional_data);

      safe_println("Control Beacon [%d]: %s Armed", current_seq, extra_info);
    } else {
      return 0;
    }
    break;
  case PACKET_TYPE_BEACON:
    if (optional_data != NULL) {
      Payload_Control_t *ctrl_payload = (Payload_Control_t *)optional_data;
      ctrl_payload->tdma_slot_us = TDMA_SLOT;
      ctrl_payload->active_nodes = get_active_nodes();
      ctrl_payload->cmd_seq = current_seq++;
      ctrl_payload->global_timestamp = (uint32_t)esp_timer_get_time();
      beacon_signal.payload.ctrl = *((Payload_Control_t *)optional_data);

      safe_println("Common Beacon [%d]: %s Armed", current_seq, extra_info);
    } else {
      return 0;
    }
    break;
  default:
    break;
  }

  ctrl_queue_enqueue(&g_tx_queue, &beacon_signal);
  return 1;
}

void broadcast_beacon_packet(RF_Packet_t *beacon_pkt) {
  SI24R1_TX_Mode();
  SI24R1_TxPacket((uint8_t *)beacon_pkt);
  SI24R1_RX_Mode();
}

// 未使用
uint8_t reset_sensors(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_RESET;

  uint8_t rc = prepare_beacons(PACKET_TYPE_CONTROL, "Reset Nodes", (void *)&signal);
  if(rc == 1)
  {
    current_state = ESP32_STATE_BEACONING;
  }
  return 1;
}

uint8_t start_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_START;

  uint8_t result =
      prepare_beacons(PACKET_TYPE_CONTROL, "Start Nodes", (void *)&signal);
  if (result == 1) {
    current_state = ESP32_STATE_RECORDING;
  }
  return result;
}

uint8_t stop_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_STOP;

  int rc = prepare_beacons(PACKET_TYPE_CONTROL, "Stop Nodes", (void *)&signal);
  if (rc == 1) {
    current_state = ESP32_STATE_BEACONING;
  }
  return rc;
}

uint8_t pause_recording(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_PAUSE;

  int rc = prepare_beacons(PACKET_TYPE_CONTROL, "Pause Nodes", (void *)&signal);
  if (rc == 1) {
    current_state = ESP32_STATE_PAUSED;
  }
  return rc;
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
  uint8_t rc =
      prepare_beacons(PACKET_TYPE_CONTROL, "Calibrate Nodes", (void *)&signal);
  if (rc != 1) {
    safe_println("ERR: calibrate_icm broadcast failed");
    return rc;
  }

  // 2. 初始化聚合会话 *
  memset(&g_calib, 0, sizeof(g_calib));
  g_calib.active = true;
  g_calib.expected_count = (uint8_t)connected_devices.size();
  g_calib.received_count = 0;
  g_calib.start_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);

  // 按已注册的node_id预填槽位，与boot_sensors()的分配顺序一致
  for (uint8_t i = 0; i < g_calib.expected_count && i < MAX_DEVICES; i++) {
    g_calib.slots[i].node_id = connected_devices[i].device_id;
    g_calib.slots[i].received = CALIB_NODE_NOT_RECEIVED;
    memset(&g_calib.slots[i].frame, 0, sizeof(Payload_IMU_t));
  }

  // 3. 切换状态，进入等待聚合阶段 
  current_state = ESP32_STATE_CALIBRATING;

  safe_printf("CALIB: Waiting %d nodes, timeout %dms\n",
              g_calib.expected_count, CALIB_SESSION_TIMEOUT_MS);
  return 0;
}

uint8_t emergency_stop(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_EMERGENCY_STOP;

  uint8_t rc = prepare_beacons(PACKET_TYPE_CONTROL, "EMERGENCY STOP Nodes",
                         (void *)&signal);
  if (rc == 1) {
    current_state = ESP32_STATE_BEACONING;
    // TODO:丢弃状态，重新初始化
  }
  return rc;
}

uint8_t common_beacon(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_SYNC;
  current_state = ESP32_STATE_BEACONING;

  return prepare_beacons(PACKET_TYPE_BEACON, "BEACON", (void *)&signal);
}

/**
 * @brief 处理单个节点发来的校准标定帧
 *        由 rf_rx_task 在识别到 PACKET_TYPE_CALIBRATE_SAMPLE 时调用
 */
void calib_session_on_recv(uint8_t node_id, const Payload_IMU_t *imu) {
  if (!g_calib.active) {
    /* 无活跃会话（可能是迟到的重传），直接丢弃 */
    safe_printf("CALIB: StalePkt from #%d, ignored\n", node_id);
    return;
  }

  /* 查找该节点对应的槽位 */
  CalibNodeSlot_t *slot = NULL;
  for (uint8_t i = 0; i < g_calib.expected_count; i++) {
    if (g_calib.slots[i].node_id == node_id) {
      slot = &g_calib.slots[i];
      break;
    }
  }

  if (slot == NULL) {
    safe_printf("CALIB: Unknown node_id=%d, ignored\n", node_id);
    return;
  }

  if (slot->received == CALIB_NODE_RECEIVED) {
    /* 重复帧保护：同一节点只取第一帧 */
    safe_printf("CALIB: DuplicatePkt from #%d, ignored\n", node_id);
    return;
  }

  /* 原样保存IMU载荷（seq_num携带成功/失败标志，quat携带q_ref） */
  memcpy(&slot->frame, imu, sizeof(Payload_IMU_t));
  slot->received = CALIB_NODE_RECEIVED;
  g_calib.received_count++;

  bool success = (imu->seq_num == 0x4000U);
  safe_printf("CALIB: Node %d -> %s (%d/%d)\n", node_id,
              success ? "OK" : "FAIL", g_calib.received_count,
              g_calib.expected_count);

  /* 全部节点已响应，立即触发汇总转发 */
  if (g_calib.received_count >= g_calib.expected_count) {
    calib_session_finalize(false);
  }
}

/**
 * @brief 结束校准会话并触发转发
 * @param is_timeout true=超时触发  false=全部节点正常响应
 */
void calib_session_finalize(bool is_timeout) {
  if (!g_calib.active)
    return;

  g_calib.active = false; // 关闭会话，防止 rf_rx_task 并发写入

  if (is_timeout) {
    safe_printf("CALIB: Session timeout after %dms, "
                "received %d/%d, flushing anyway\n",
                (uint32_t)(esp_timer_get_time() / 1000ULL) - g_calib.start_ms, g_calib.received_count,
                g_calib.expected_count);
  } else {
    safe_printf("CALIB: All nodes responded in %dms\n",
                (uint32_t)(esp_timer_get_time() / 1000ULL) - g_calib.start_ms);
  }
  calib_flush_to_ble();

  // 恢复状态机
  common_beacon();
}

// 初始化/重置统计表（boot_sensors完成后调用）
void health_stats_reset(void) {
  memset(g_node_stats, 0, sizeof(g_node_stats));
  g_node_stats_count = 0;
  g_last_health_report_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);

  for (uint8_t i = 0; i < connected_devices.size() && i < MAX_DEVICES; i++) {
    g_node_stats[i].node_id = connected_devices[i].device_id;
    g_node_stats[i].last_seq_snapshot = 0;
    g_node_stats[i].recv_count_snapshot = 0;
    g_node_stats[i].recv_count_total = 0;
  }
  g_node_stats_count = (uint8_t)std::min((int)connected_devices.size(), MAX_DEVICES);
}

// 每收到一帧DATA时调用，更新对应节点的帧计数(未使用)
void health_stats_on_recv(uint8_t node_id, uint32_t seq_num) {
  for (uint8_t i = 0; i < g_node_stats_count; i++) {
    if (g_node_stats[i].node_id == node_id) {
      g_node_stats[i].recv_count_total++;

      /* 仅更新seq快照（取最新值，用于下次周期计算expected） */
      g_node_stats[i].last_seq_snapshot = seq_num;
      return;
    }
  }
}