/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 1.2.2, 260227

        main.cpp

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "main.h"
#include "control.h "
#include "control.h"
#include <Arduino.h>
#include <cstdint>

EventGroupHandle_t boot_sensors_event_group = NULL;
TaskHandle_t boot_sensors_task_handle = NULL;

// 全局打印互斥锁
SemaphoreHandle_t g_print_mutex = NULL;
// 全局SPI互斥锁
SemaphoreHandle_t g_spi_mutex = NULL;
// 全局发送队列互斥锁
SemaphoreHandle_t g_txqueue_mutex = NULL;

// 全局变量
uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t start_sync_cd = 0;
uint32_t received_count = 0;
uint32_t current_seq = 1;

CtrlQueue g_tx_queue; // ESP32发送缓冲区
CtrlQueue g_rx_queue; // ESP32接收缓冲区

// 维护当前正在广播的全局信标帧
RF_Packet_t current_beacon;
bool has_valid_beacon = false;

// 串口复位命令检测相关变量
char serialResetCmd[4] = {0}; // 存储接收"RST"命令
uint8_t serialCmdIndex = 0;   // 命令字符索引

std::vector<DeviceInfo> connected_devices; // 设备列表
bool is_initialized = false; // 指示设备是否完成全部初始化，可开始工作

// BLE 配置
#define bleServerName "ESP32-S3-RF-BLE"
#define SERVICE_UUID "91bad492-b950-4226-aa2b-4ede9fa42f59"
#define RF_DATA_CHARACTERISTIC_UUID "cba1d466-344c-4be3-ab3f-189f80dd7518"

bool deviceConnected = false; // BLE设备连接状态
BLECharacteristic
    rfDataCharacteristic(RF_DATA_CHARACTERISTIC_UUID,
                         BLECharacteristic::PROPERTY_READ |
                             BLECharacteristic::PROPERTY_WRITE |
                             BLECharacteristic::PROPERTY_NOTIFY |
                             BLECharacteristic::PROPERTY_INDICATE); // BLE特征

// BLE服务器回调
class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) {
    deviceConnected = true;
    safe_println("BLE CONNECTED");
    // 连接后禁用广告，减少资源占用
    delay(200);
    pServer->getAdvertising()->stop();
  };

  void onDisconnect(BLEServer *pServer) {
    deviceConnected = false;
    safe_println("BLE DISCONNECTED");
    // 断开后重新开始广播
    delay(200);
    pServer->getAdvertising()->start();
  }
};

// 检测到BLE特征被写后的回调，即监测手机端来的BLE控制信号
class MyCharacteristicCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) {
    std::string value = pCharacteristic->getValue();
    if (value.length() == sizeof(CtrlSignalTypedef)) {
      // 调用解析函数处理控制信号
      analyze_ble_ctrl((uint8_t *)value.c_str());
    }
  }
};

void setup() {
  Serial.begin(115200);

  // 初始化全局打印互斥锁（必须在任何打印之前）
  g_print_mutex = xSemaphoreCreateMutex();
  if (g_print_mutex == NULL) {
    // 互斥锁创建失败，无法进行线程安全的打印
    while (1)
      ;
  }

  safe_println("P.VibrantMotion, ESP32-S3 Unit, Ver %02X", VERSION_TYPE);

  // 初始化Si24R1
  pinMode(CE_PIN, OUTPUT);
  pinMode(CSN_PIN, OUTPUT);
  digitalWrite(CE_PIN, LOW);
  digitalWrite(CSN_PIN, HIGH);

  // 初始化HSPI
  hspi.begin(HSPI_SCK, HSPI_MISO, HSPI_MOSI, CSN_PIN);
  hspi.setBitOrder(MSBFIRST);
  hspi.setDataMode(SPI_MODE0);
  hspi.setFrequency(1000000);

  if (SI24R1_Check()) {
    safe_println("Si24R1 not detected! Check wiring.");
    while (1)
      ;
  }
  SI24R1_Config();
  SI24R1_RX_Mode();
  safe_println("Si24R1 initialized");

  // 初始化发送缓冲区
  tx_queue_init(&g_tx_queue);
  ctrl_queue_init(&g_ctrl_queue);

  srand(millis()); // 初始化随机数发生器

  g_spi_mutex = xSemaphoreCreateMutex();
  if (g_spi_mutex == NULL) {
    while (1)
      ;
  }
  g_txqueue_mutex = xSemaphoreCreateMutex();
  if (g_txqueue_mutex == NULL) {
    while (1)
      ;
  }

  // 初始化BLE
  BLEDevice::init(bleServerName);
  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  // 创建服务和特征
  BLEService *pService = pServer->createService(SERVICE_UUID);
  pService->addCharacteristic(&rfDataCharacteristic);
  rfDataCharacteristic.setCallbacks(new MyCharacteristicCallbacks());
  // 添加BLE2902描述符（必须，用于客户端启用通知）
  BLEDescriptor rfDataDesc(BLEUUID((uint16_t)0x2901)); // 特征用户描述符UUID
  rfDataDesc.setValue(
      "RF Received Data"); // 自定义特征名称（手机端会显示这个字符串）
  rfDataCharacteristic.addDescriptor(&rfDataDesc);
  rfDataCharacteristic.addDescriptor(new BLE2902());

  pService->start();
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06); // 广告间隔配置
  pServer->getAdvertising()->start();
  safe_println("BLE initialized.");
}

void loop() {
  // 处理串口复位命令
  if (Serial.available() > 0) {
    char c = Serial.read();

    // 过滤换行符和回车符，避免干扰
    if (c == '\r' || c == '\n') {
      // 遇到换行符时重置缓冲区，避免残留字符影响判断
      serialCmdIndex = 0;
      memset(serialResetCmd, 0, 4);
    }

    // 存储接收的字符到缓冲区
    if (serialCmdIndex < 3) {
      serialResetCmd[serialCmdIndex++] = c;
    } else {
      // 缓冲区已满，重置索引从头开始
      serialCmdIndex = 0;
      memset(serialResetCmd, 0, 4);
    }

    // 当接收满3个字符时检查是否为"RST"
    if (serialCmdIndex == 3) {
      if (strcmp(serialResetCmd, "RST") == 0) {
        safe_println("Received reset command, restarting...");
        delay(100);    // 等待消息发送完成
        ESP.restart(); // 触发硬件复位
      } else {
        // 不是目标命令，移位缓冲区继续接收（处理连续输入情况）
        serialResetCmd[0] = serialResetCmd[1];
        serialResetCmd[1] = serialResetCmd[2];
        serialCmdIndex = 2;
      }
    }
  }

  // 定期广播信标帧
  unsigned long current_time = millis();
  if (current_time - last_beacon_time >= BEACON_INTERVAL_MS) {
    last_beacon_time = current_time;

    // 尝试从发送队列取出最新的配置帧 (如有新的状态指令，覆盖当前信标)
    RF_Packet_t new_beacon;
    // 假设您的队列出队函数返回 0/true 表示成功拿到数据
    if (ctrl_queue_dequeue(&g_tx_queue, &new_beacon)) {
      memcpy(&current_beacon, &new_beacon, sizeof(RF_Packet_t));
      has_valid_beacon = true;
    }

    // 如果当前存有合法的信标帧，执行发送
    if (has_valid_beacon) {
      // 更新全局微秒级时间戳，这是所有 STM32 节点进行 TDMA 对齐的绝对基准！
      if (current_beacon.header.packet_type == PACKET_TYPE_CONTROL) {
        current_beacon.payload.sync_ctrl.global_timestamp = micros();
      }

      // 切换模式并发送
      broadcast_beacon_packet(&current_beacon);
    }
  }

  // 处理Si24R1接收
  uint8_t status = SI24R1_Read_Reg(STATUS);
  if (status & RX_DR) {

    SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
    // 区分控制信号包和数据包
    RF_Packet_t *rf = (RF_Packet_t *)rx_buffer;

    SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志

    switch (rf->header.packet_type) {
    case PACKET_TYPE_CONTROL:
      ctrl_queue_enqueue(&g_rx_queue, rf);
      break;
    case PACKET_TYPE_DATA:
      add_device(rf->header.node_id); // 确保设备已在列表
      update_device_data(rf->header.node_id, rf->payload.imu.seq_num,
                         rx_buffer);

      // TODO: 数据转发给上层
      safe_print("Received Sensor Data: ID=");
      safe_print(rf->payload.imu.seq_num);
      safe_print(", from #");
      safe_printf("%02X", rf->header.node_id);
      safe_println();
      break;
    default:
      break;
    }
  }
}

// 添加新设备
void add_device(uint8_t device_id) {
  if (find_device_index(device_id) == -1) {
    connected_devices[device_count].device_id = device_id;
    connected_devices[device_count].last_seq = 0;
    connected_devices[device_count].device_state = DEVICE_STATE_OK;
    memset(connected_devices[device_count].latest_data, 0, PAYLOAD_SIZE);

    safe_println("Added new device: 0x%02X", device_id);
  }
}

// 获取当前活跃的节点数量
uint16_t get_active_nodes() {
  uint16_t result = 0;
  for (const auto &node : connected_devices) {
    if (node.device_state == DEVICE_STATE_OK)
      result++;
  }
  return result;
}

// 通过三次握手，自动唤醒周围的STM32从机
uint8_t boot_sensors() {
  // 向传感器群发送设备发现信号
  RF_Packet_t syn_signal;
  memset(&syn_signal, 0, sizeof(syn_signal)); // 先整体清零
  beacon_signal.header.packet_type = PACKET_TYPE_INITIALIZE_DISCOVERY;
  beacon_signal.header.node_id = 0xFE;

  // 发送SYN
  send_ctrl_signal(&syn_signal, "SYN (First handshake)",
                   PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
                   FLAG_VALID_SIGNAL);
  current_seq++;

  // 2. 初始化ACK收集变量
  CtrlQueue ack_queue;
  ctrl_queue_init(&ack_queue); // 初始化队列
  uint8_t valid_ack_count = 0; // 有效从机计数

  const uint32_t HANDSHAKE_TIMEOUT = 600; // 超时时间
  const uint32_t start_time = millis();
  uint8_t next_available_id = 1; // 从0开始分配ID

  // 3. 等待从机ACK（第二次握手）
  while (millis() - start_time < HANDSHAKE_TIMEOUT) {
    volatile uint8_t status = SI24R1_Read_Reg(STATUS);
    if (status & RX_DR) {
      uint8_t rx_buf[PAYLOAD_SIZE];
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buf, PAYLOAD_SIZE);
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);

      CtrlSignalTypedef *rx_signal = (CtrlSignalTypedef *)rx_buf;
      if (!ctrl_queue_enqueue(&ack_queue, rx_signal)) {
        safe_println("ACK queue full! Dropping packet.");
      } else {
        safe_println("ACK cached");
      }
    }
  }
  delay(110);

  // 4. 处理第二次握手包，提取单播地址并发送第三次握手
  CtrlSignalTypedef rx_signal;
  while (ctrl_queue_dequeue(&ack_queue, &rx_signal)) {
    auto rx_checksum = calc_checksum(&rx_signal);
    if (rx_checksum != rx_signal.checksum) {
      safe_println(
          "Invalid checksum: Expected 0x%02X, Got 0x%02X. Sending NAK:",
          rx_checksum, rx_signal.checksum);
      continue;
    }

    // 验证是否为有效第二次握手包（ACK+SYN)
    if ((rx_signal.comm_flag & COMM_FLAG_ACK) &&
        (rx_signal.comm_flag & COMM_FLAG_SYN) &&
        (rx_signal.target_id == CONTROLLER_ID ||
         rx_signal.target_id == TARGET_BROADCAST) &&
        rx_signal.packet_type & PACKET_TYPE_INITIALIZE &&
        rx_signal.packet_type & PACKET_TYPE_HANDSHAKES) {

      // 提取STM32发送的单播地址
      uint8_t stm32_unicast_addr[5];
      memcpy(stm32_unicast_addr, rx_signal.unicast_addr,
             5); // 从第二次握手包获取单播地址

      // 分配设备ID并记录
      uint8_t assigned_id = next_available_id++;
      valid_ack_count++;
      safe_println("Assigning ID 0x%02X to device 0x%02X ", assigned_id,
                   rx_signal.main_id);

      delay(1);
      // 5. 发送第三次握手包（按提取的单播地址发送）
      // CtrlSignalTypedef third_ack_signal;
      // memset(&third_ack_signal, 0, sizeof(third_ack_signal));
      // third_ack_signal.main_id = CONTROLLER_ID;
      // third_ack_signal.target_id = rx_signal.main_id;
      // third_ack_signal.control_signal = CTRL_SIGNAL_START;
      // third_ack_signal.comm_flag = COMM_FLAG_ACK;
      // third_ack_signal.sequence_num = rx_signal.sequence_num + 1;
      // third_ack_signal.timestamp = micros();
      // third_ack_signal.alloc_id = assigned_id;
      // third_ack_signal.checksum = 0;
      // third_ack_signal.checksum = calc_checksum(&third_ack_signal);

      // if (current_seq != third_ack_signal.sequence_num)
      //   current_seq = third_ack_signal.sequence_num;

      // // 按STM32提供的单播地址发送第三次握手
      // send_ctrl_signal(&third_ack_signal, "ACK (Third handshake)",
      //                  PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
      //                  FLAG_VALID_SIGNAL, stm32_unicast_addr);

      // 记录单播地址到DeviceInfo
      add_device(assigned_id); // 先添加设备
      int dev_idx = find_device_index(assigned_id);
      if (dev_idx != -1) {
        memcpy(connected_devices[dev_idx].unicast_addr, stm32_unicast_addr,
               5); // 保存单播地址
      }

      memset(&rx_signal, 0, sizeof(rx_signal));
    } else {
      safe_println("Invalid ACK packet, skipped");
    }
  }

  // 握手结束后强制重置接收模式，确保寄存器状态正常
  SI24R1_RX_Mode();
  // 清除所有可能残留的中断标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);
  // 清空接收FIFO
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_RX);
  digitalWrite(CSN_PIN, HIGH);

  // 5. 汇总结果
  safe_println("Handshake completed. Total %d subsensors responded.",
               valid_ack_count);

  is_initialized = true;
  return valid_ack_count;
}

// 查找设备在列表中的索引
int find_device_index(uint8_t device_id) {
  for (int i = 0; i < device_count; i++) {
    if (connected_devices[i].device_id == device_id) {
      return i;
    }
  }
  return -1;
}

// 更新设备数据
void update_device_data(uint8_t device_id, uint16_t seq, uint8_t *data) {
  int index = find_device_index(device_id);
  if (index != -1) {
    // 更新最新序列号和数据
    connected_devices[index].last_seq = seq;
    memcpy(connected_devices[index].latest_data, data, PAYLOAD_SIZE);
    connected_devices[index].device_state = DEVICE_STATE_OK;
  }
}

uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp,
                     uint8_t optional_alloc_id = 0x00) {
  // 发送BLE ACK
  // BLE_SegmentTypedef ack_signal;
  // memset(&ack_signal, 0, offsetof(BLE_SegmentTypedef, data_packets));
  // ack_signal.version_type = VERSION_TYPE;
  // ack_signal.control_signal = ctrl_signal;
  // ack_signal.comm_flag = comm_flag;
  // ack_signal.timestamp = timestamp;
  // ack_signal.sequence_num = sequence_num;
  // get_ble_mac(ack_signal.controller_mac_addr);
  CtrlSignalTypedef ack_signal;
  memset(&ack_signal, 0, sizeof(ack_signal));
  ack_signal.main_id = CONTROLLER_ID;
  ack_signal.target_id = target_id;
  ack_signal.version_type = VERSION_TYPE;
  ack_signal.control_signal = ctrl_signal;
  ack_signal.comm_flag = comm_flag;
  ack_signal.sequence_num = sequence_num;
  ack_signal.timestamp = timestamp;
  ack_signal.alloc_id = optional_alloc_id;
  memset(ack_signal.reserved, 0, sizeof(ack_signal.reserved));
  ack_signal.checksum = 0;
  ack_signal.checksum = calc_checksum(&ack_signal);
  uint8_t data[PAYLOAD_SIZE];
  memcpy(data, &ack_signal, PAYLOAD_SIZE);
  rfDataCharacteristic.setValue(data, PAYLOAD_SIZE);
  rfDataCharacteristic.notify();
  delay(10); // 给BLE一点处理时间
  return 1;  // 成功
}

uint8_t analyze_ble_ctrl(uint8_t *ack_data) {
  // 检查输入数据指针有效性
  if (ack_data == nullptr) {
    safe_println("Invalid ack data pointer");
    return 0xFF; // 无效指针错误
  }

  // 将接收数据转换为控制信号结构
  CtrlSignalTypedef *ctrl_signal = (CtrlSignalTypedef *)ack_data;

  // 1. 校验和验证
  uint8_t calculated_checksum = calc_checksum(ctrl_signal);
  if (calculated_checksum != ctrl_signal->checksum) {
    safe_println("Checksum mismatch: calculated 0x%02X, received 0x%02X",
                 calculated_checksum, ctrl_signal->checksum);

    return 1; // 校验和错误
  }

  // 2. 目标ID验证（必须是当前控制器ID或广播地址）
  if (ctrl_signal->target_id != CONTROLLER_ID &&
      ctrl_signal->target_id != TARGET_BROADCAST) {
    safe_println("Invalid target ID: 0x%02X (expected 0x%02X or 0x%02X)",
                 ctrl_signal->target_id, CONTROLLER_ID, TARGET_BROADCAST);

    return 2; // 目标ID错误
  }

  // 3. 控制信号合法性验证（仅允许定义的位组合）
  const uint8_t VALID_CTRL_MASK =
      CTRL_SIGNAL_EMERGENCY_STOP | CTRL_SIGNAL_RESET | CTRL_SIGNAL_STOP |
      CTRL_SIGNAL_PAUSE | CTRL_SIGNAL_RESUME | CTRL_SIGNAL_START |
      CTRL_SIGNAL_CALIBRATE | CTRL_SIGNAL_SYNC;
  if ((ctrl_signal->control_signal & ~VALID_CTRL_MASK) != 0) {
    safe_println("Invalid control signal: 0x%02X (invalid bits set)",
                 ctrl_signal->control_signal);

    return 3; // 控制信号包含无效位
  }

  // 4. 通信标志合法性验证（仅允许定义的标志组合）
  const uint8_t VALID_COMM_MASK =
      COMM_FLAG_SYN | COMM_FLAG_ACK | COMM_FLAG_URG | COMM_FLAG_RST |
      COMM_FLAG_FIN | COMM_FLAG_PSH | COMM_FLAG_TIMEOUT | COMM_FLAG_ERROR;
  if ((ctrl_signal->comm_flag & ~VALID_COMM_MASK) != 0) {
    safe_println("Invalid comm flags: 0x%02X (invalid bits set)",
                 ctrl_signal->comm_flag);

    return 4; // 通信标志包含无效位
  }

  // 所有验证通过，开始解析
  uint8_t last_sequence_num =
      ctrl_signal->sequence_num + 1; // 记录上次收到的序列号

  // 解析控制信号（框架）
  if (ctrl_signal->control_signal & CTRL_SIGNAL_EMERGENCY_STOP) {
    safe_println("[BLESignal] Emergency resume signal detected");
    start_sync_cd = 5000; // 启动同步CD计时
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_EMERGENCY_STOP,
                     last_sequence_num, micros())) {
      if (emergency_stop() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_RESET) {
    safe_println("[BLESignal] RESET");
    start_sync_cd = 5000; // 启动同步CD计时
    if (send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
                     last_sequence_num, micros())) {
      // 初始化：唤醒传感器 发送事件给传感器任务，避免直接调用
      xEventGroupSetBits(boot_sensors_event_group, BOOT_SENSORS_EVENT);
      // 发送BLE确认回复
      send_ble_ack(ctrl_signal->main_id, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
                   ctrl_signal->sequence_num, micros());
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_STOP) {
    safe_println("[BLESignal] STOP");
    start_sync_cd = 5000; // 启动同步CD计时
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_STOP,
                     last_sequence_num, micros())) {
      if (stop_recoring() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_PAUSE) {
    safe_println("[BLESignal] PAUSE");
    start_sync_cd = 5000; // 启动同步CD计时
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE,
                     last_sequence_num, micros())) {
      if (pause_recording() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_RESUME) {
    safe_println("[BLESignal] RESUME");
    start_sync_cd = 5000; // 启动同步CD计时
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_RESUME,
                     last_sequence_num, micros())) {
      if (resume_recording() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_START) {
    safe_println("[BLESignal] START");
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_START,
                     last_sequence_num, micros())) {
      if (start_recoring() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_CALIBRATE) {
    safe_println("[BLESignal] CALIBRATE");
    start_sync_cd = 5000; // 启动同步CD计时
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_CALIBRATE,
                     last_sequence_num, micros())) {
      if (calibrate_icm() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_SYNC) {
    start_sync_cd = 5000; // 启动同步CD计时
    safe_println("[BLESignal] SYNC");
    // TODO: 实现同步逻辑
  }

  return 0; // 解析成功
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
