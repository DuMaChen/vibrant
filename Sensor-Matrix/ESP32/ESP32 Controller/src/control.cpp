
#include "control.h"
#include "control.h "
#include <Arduino.h>
#include <cstddef>
#include <cstdlib>
#include <cstring>

extern SemaphoreHandle_t g_txqueue_mutex;
extern CtrlQueue g_tx_queue;     // ESP32发送缓冲区
extern CtrlQueue g_rx_queue; // ESP32接收缓冲区

extern uint32_t current_seq;

extern uint16_t get_active_nodes();


// 初始化队列
void ctrl_queue_init(CtrlQueue *queue) { memset(queue, 0, sizeof(CtrlQueue)); }

// 非阻塞入队（队列满则丢弃）
bool ctrl_queue_enqueue(CtrlQueue *queue, const CtrlSignalTypedef *signal) {
  xSemaphoreTake(g_txqueue_mutex, portMAX_DELAY);
  if (queue->count >= CTRL_QUEUE_SIZE) {
    xSemaphoreGive(g_txqueue_mutex);
    safe_println("Control queue full, dropping packet");
    return false;
  }
  queue->buffer[queue->tail] = *signal;
  queue->tail = (queue->tail + 1) % CTRL_QUEUE_SIZE;
  queue->count++;
  xSemaphoreGive(g_txqueue_mutex);
  return true;
}

// 非阻塞出队（队列为空则返回false）
bool ctrl_queue_dequeue(CtrlQueue *queue, CtrlSignalTypedef *signal) {
  xSemaphoreTake(g_txqueue_mutex, portMAX_DELAY);
  if (queue->count == 0) {
    xSemaphoreGive(g_txqueue_mutex);
    return false;
  }
  *signal = queue->buffer[queue->head];
  queue->head = (queue->head + 1) % CTRL_QUEUE_SIZE;
  queue->count--;
  xSemaphoreGive(g_txqueue_mutex);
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

  // 根据包类型，填充可选数据。对于这两种类型包来说可选数据是必须的，ESP32暂时不会发其他类型的包
  switch (packet_type) {
  case PACKET_TYPE_INITIALIZE_DISCOVERY:
    if (optional_data != NULL) {
      beacon_signal.payload.reg = *((Payload_Register_t *)optional_data);
    }
    else
    {
        return 1;
    }
    break;
  case PACKET_TYPE_CONTROL:
    if (optional_data != NULL) {
      Payload_Control_t * ctrl_payload = (Payload_Control_t *)optional_data;
      ctrl_payload->tdma_slot_us = TDMA_SLOT;
      ctrl_payload->active_nodes = get_active_nodes();
      ctrl_payload->cmd_seq = current_seq++;
      ctrl_payload->global_timestamp = micros();
      beacon_signal.payload.ctrl = *((Payload_Control_t *)optional_data);

      safe_println("Sending Beacon [%d]: %s", current_seq, extra_info);
    }
    else {
        return 1;
    }
    break;
  default:
    break;
  }

  ctrl_queue_enqueue(&g_tx_queue ,&beacon_signal);
  return 0;
}

void broadcast_beacon_packet(RF_Packet_t *beacon_pkt) {
      SI24R1_TX_Mode();
      SI24R1_TxPacket((int *)beacon_pkt);
      SI24R1_RX_Mode();
}

uint8_t reset_sensors(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_RESET;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Reset Nodes", (void *)&signal);
}

uint8_t start_recoring(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_START;

  return prepare_beacons(PACKET_TYPE_CONTROL, "Start Nodes", (void *)&signal);
}

uint8_t stop_recoring(void) {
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

  return prepare_beacons(PACKET_TYPE_CONTROL, "Calibrate Nodes", (void *)&signal);
}

uint8_t emergency_stop(void) {
  Payload_Control_t signal;
  memset(&signal, 0, sizeof(signal));
  signal.current_command = CTRL_SIGNAL_EMERGENCY_STOP;

  return prepare_beacons(PACKET_TYPE_CONTROL, "EMERGENCY STOP Nodes", (void *)&signal);
}


// 发送控制信号，支持单播/广播模式
uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info,
                         uint8_t packet_type = PACKET_TYPE_CONTROL,
                         uint8_t flags_extended = FLAG_EXTENDED_EMPTY,
                         uint8_t *unicast_addr = NULL) {
  // 计算校验和
  ctrl_signal->version_type = VERSION_TYPE;
  if (ctrl_signal->ttl == 0) // 如果没有显式指定TTL则TTL设为5
    ctrl_signal->ttl = 5;
  if (ctrl_signal->acknowledged_seq == 0)
    ctrl_signal->acknowledged_seq = ctrl_signal->sequence_num + 1;
  ctrl_signal->packet_type = packet_type;
  ctrl_signal->flags_extended = flags_extended;
  uint8_t checksum = calc_checksum(ctrl_signal);
  ctrl_signal->checksum = checksum;

  uint8_t tx_data[PAYLOAD_SIZE] = {0};
  memcpy(tx_data, ctrl_signal, sizeof(CtrlSignalTypedef));

  // 确定目标ID：如果是广播为0xFF，否则用target_id
  uint8_t store_target =
      (unicast_addr == NULL) ? TARGET_BROADCAST : ctrl_signal->target_id;
  // 存入发送缓冲区，用于可能的NAK重传，如TTL<=1则直接丢弃
  if (ctrl_signal->ttl > 1) {
    tx_queue_put(&g_tx_queue, tx_data, ctrl_signal->sequence_num,
                 ctrl_signal->timestamp, store_target);
  }

  // 调试：打印发送的数据
  // safe_println("Pkt to be sent:");
  // print_rf_packet(tx_data);
  vTaskDelay(pdMS_TO_TICKS(1));

  // 根据地址类型选择发送模式（单播/广播）
  if (unicast_addr != NULL) {
    SI24R1_TX_Unicast_Mode(unicast_addr); // 单播模式
  } else {
    SI24R1_TX_Mode(); // 广播模式
  }

  SI24R1_TxPacket(tx_data);

  // 等待发送完成（保持原有逻辑）
  uint32_t tx_start = millis();
  uint8_t tx_status = 0;
  while (1) {
    tx_status = SI24R1_Read_Reg(STATUS);
    if (tx_status & (TX_DS | MAX_RT)) {
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
      break;
    }
    if (millis() - tx_start > 1500) {
      safe_print("TX Timeout! ");
      break;
    }
    delay(1);
  }

  // 清空发送FIFO并切回接收模式
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);
  SI24R1_RX_Mode();

  // 状态判断

}

