/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 2.2.0, 260421

        bleControl.cpp

  Copyright (c) 2026 Vibrant Motion, the Project. All rights reserved.
*/

#include "bleControl.h"
#include "control.h"
#include "main.h"
#include "print.h"
#include "utility.h"
#include <Arduino.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

extern MainControllerState current_state;

extern BLECharacteristic *pControlCharacteristic;
extern BLECharacteristic *pStatusCharacteristic;
extern BLECharacteristic *pDataStreamCharacteristic;

extern BleControlPkt_t latest_ble_signal;
extern CtrlQueue<ImuDataFrame_t> g_imu_data_queue; // IMU数据缓冲区

extern volatile bool has_pending_ble_cmd;
extern volatile uint8_t pending_cmd_type;
extern QueueHandle_t rf_cmd_queue;
extern CalibSession_t g_calib;
extern std::vector<DeviceInfo> connected_devices;

extern NodeStatSnapshot_t g_node_stats[MAX_DEVICES];
extern uint8_t g_node_stats_count;
extern uint32_t g_last_health_report_ms;

bool check_charactristic(BLECharacteristic *ch) {
  // 安全提取 BLE2902 描述符并检查 Notify 开关
  BLEDescriptor *pDesc = ch->getDescriptorByUUID(BLEUUID((uint16_t)0x2902));
  if (pDesc != nullptr) {
    BLE2902 *p2902 = (BLE2902 *)pDesc;
    if (!p2902->getNotifications()) {
      safe_println(
          "Status CHAR was not subscribed by Flutter yet. Dropping ACK.");
      return false; // 静默失败，防止底层报错
    }
  } else {
    return false; // 连描述符都没找到，直接退出
  }
  return true;
}

// 通过Status特征，发送BLE ACK
uint8_t send_ble_ack() {
  if (current_state != ESP32_STATE_DISCONNECTED &&
      current_state != ESP32_STATE_NOT_INITIALIZED) {

    if (check_charactristic(pStatusCharacteristic)) {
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
    return 0;
  }
  return 0; // 失败
}

// 通过Status特征，发送BLE NAK
uint8_t send_ble_nak() {
  if (current_state != ESP32_STATE_DISCONNECTED &&
      current_state != ESP32_STATE_NOT_INITIALIZED) {
    if (check_charactristic(pStatusCharacteristic)) {
      return 0;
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

uint8_t send_health_status() {
  if (current_state != ESP32_STATE_DISCONNECTED &&
      current_state != ESP32_STATE_NOT_INITIALIZED) {
    if (check_charactristic(pStatusCharacteristic)) {
      return 0;
    }
    BleStatusPkt_t pkt;
    memset(&pkt, 0, sizeof(pkt));

    pkt.type = BLE_NOTIFY_STATUS; /* 你已有的枚举值 */

    BleHealthData_t *h = &pkt.payload.health;
    h->sys_state = current_state;
    h->active_nodes = (uint8_t)min((int)connected_devices.size(), MAX_DEVICES);

    uint32_t now_ms = (uint32_t)millis();
    uint32_t delta_ms = now_ms - g_last_health_report_ms;
    /* 防止除零：delta异常时跳过本次 */
    if (delta_ms == 0)
      return 0;

    for (uint8_t i = 0; i < h->active_nodes; i++) {
      NodeStatSnapshot_t *stat = &g_node_stats[i];
      h->nodes[i].node_id = stat->node_id;
      h->nodes[i].battery = 100; /* 暂时全填100，待电量上报接入 */

      /* ── 丢包率计算 ──────────────────────────────────────
       * expected：按TDMA时隙推算这段时间内应收到的帧数
       *   delta_ms / TDMA_SLOT(ms) = 理论帧数
       * received：实际计数增量
       *
       * 注意：seq_num在STM32侧是uint16_t，会溢出回绕；
       * 由于我们用的是recv_count（ESP32自己计数），不依赖seq差值，
       * 回绕问题自动规避。
       */
      uint32_t recv_delta = stat->recv_count_total - stat->recv_count_snapshot;

      /* 预期帧数 = 经过时间 / 单个TDMA时隙 */
      uint32_t expected = delta_ms / TDMA_SLOT;
      if (expected == 0)
        expected = 1; /* 至少期望1帧，避免除零 */

      uint8_t loss_pct = 0;
      if (recv_delta < expected) {
        /* loss = (未收到帧数 / 预期帧数) * 100，限幅到[0,100] */
        uint32_t lost = expected - recv_delta;
        loss_pct = (uint8_t)min((uint32_t)100, lost * 100UL / expected);
      }
      h->nodes[i].packet_loss = loss_pct;

      /* 更新快照，为下一周期做准备 */
      stat->recv_count_snapshot = stat->recv_count_total;
    }

    /* 更新上报时刻 */
    g_last_health_report_ms = now_ms;

    /* BLE Notify */
    size_t pkt_size = sizeof(uint8_t)               /* type */
                      + sizeof(MainControllerState) /* sys_state */
                      + sizeof(uint8_t)             /* active_nodes */
                      + h->active_nodes * sizeof(NodeHealth_t);

    pStatusCharacteristic->setValue((uint8_t *)&pkt, pkt_size);
    pStatusCharacteristic->notify();

    safe_printf("HEALTH: state=%d nodes=%d\n", h->sys_state, h->active_nodes);
    for (uint8_t i = 0; i < h->active_nodes; i++) {
      safe_printf("  node#%d bat=%d%% loss=%d%%\n", h->nodes[i].node_id,
                  h->nodes[i].battery, h->nodes[i].packet_loss);
    }
    return 1; // 成功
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
  case CTRL_SIGNAL_CALIBRATE:
  case CTRL_SIGNAL_SYNC:
    break;
  default:
    result = -1;
    break;
  }

  // 2. 根据验证结果立刻发送 ACK/NAK
  if (result >= 0) {
    send_ble_ack();

    // 验证通过后，将指令挂起，通知 loop() 完成耗时操作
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

/**
 * @brief 将所有节点的校准结果分页打包，通过BLE推送给Flutter
 *
 * 分页逻辑与 BleDataStreamPkt_t 普通数据流完全一致：
 *   每页最多 MAX_FRAMES_PER_BLE_PKT(7) 帧
 *   每帧 = ImuDataFrame_t { node_id(1B) + Payload_IMU_t(30B) } = 31B
 *   每页最大 = 1 + 7*31 = 218B
 *
 * Flutter侧识别校准帧的依据：
 *   frame.imu_data.seq_num == 0x4000(成功) 或 0x0000(失败)
 *   同时 accel/gyro/linear_acc 全零（普通数据帧这些字段不会全零）
 */
void calib_flush_to_ble(void) {
  uint8_t total = g_calib.expected_count;
  uint8_t sent = 0;

  /* 对未响应的节点补填失败帧，确保Flutter收到完整的节点列表 */
  for (uint8_t i = 0; i < total; i++) {
    if (g_calib.slots[i].received == CALIB_NODE_NOT_RECEIVED) {
      /* 超时节点：seq_num=0x0000，quat全零，表示失败 */
      memset(&g_calib.slots[i].frame, 0, sizeof(Payload_IMU_t));
      g_calib.slots[i].frame.seq_num = 0x0000U;
      safe_printf("CALIB: Node %d timeout, filled with FAIL frame\n",
                  g_calib.slots[i].node_id);
    }
  }

  /* 分页发送 */
  while (sent < total) {

    BleDataStreamPkt_t ble_pkt;
    memset(&ble_pkt, 0, sizeof(ble_pkt));

    /* 本页实际帧数：剩余帧数与单包上限取小 */
    uint8_t frames_this_page = ((total - sent) < MAX_FRAMES_PER_BLE_PKT)
                                   ? (total - sent)
                                   : MAX_FRAMES_PER_BLE_PKT;

    ble_pkt.frame_count = frames_this_page;

    for (uint8_t f = 0; f < frames_this_page; f++) {
      CalibNodeSlot_t *slot = &g_calib.slots[sent + f];

      ble_pkt.frames[f].node_id = slot->node_id;

      /*
       * 直接拷贝原始 Payload_IMU_t：
       *   seq_num       = 0x4000(成功) / 0x0000(失败)
       *   quat[0..3]    = q_ref（Q15，仅成功帧有效）
       *   accel/gyro/linear_acc = 全零（memset保证）
       *   local_time_delta = STM32填写的原始值（可选，Flutter可忽略）
       */
      memcpy(&ble_pkt.frames[f].imu_data, &slot->frame, sizeof(Payload_IMU_t));
    }

    /* 计算实际发送字节数，避免发送结构体末尾的无效padding */
    uint16_t pkt_size = 1u /* frame_count */
                        + (uint16_t)frames_this_page * sizeof(ImuDataFrame_t);

    pDataStreamCharacteristic->setValue((uint8_t *)&ble_pkt, pkt_size);
    pDataStreamCharacteristic->notify();

    // safe_printf("CALIB: BLE page sent: %d frames (%d bytes), "
    //             "progress %d/%d\n",
    //             frames_this_page, pkt_size, sent + frames_this_page, total);

    sent += frames_this_page;

    /*
     * 分页间延迟：
     * BLE栈需要时间处理上一个Notify，防止包丢失。
     * 与 boot_sensors() 中页间 delay(3) 的理由一致。
     */
    if (sent < total) {
      delay(5);
    }
  }

  safe_printf("CALIB: All %d node results flushed to Flutter\n", total);
}