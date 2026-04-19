/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 2.1.0, 260415

        main.cpp

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "main.h"
#include "Si24R1.h"
#include "bleControl.h"
#include "control.h"
#include "print.h"
#include <Arduino.h>
#include <cstdint>
#include <string>

template <typename T>
extern void ctrl_queue_init(CtrlQueue<T> *queue, SemaphoreHandle_t *mutex);
template <typename T>
extern bool ctrl_queue_enqueue(CtrlQueue<T> *queue, const T *item);
template <typename T>
extern bool ctrl_queue_dequeue(CtrlQueue<T> *queue, T *item);

// 全局打印互斥锁
SemaphoreHandle_t g_print_mutex = NULL;
// 全局SPI互斥锁
SemaphoreHandle_t g_spi_mutex = NULL;
// 全局发送队列互斥锁
SemaphoreHandle_t g_txqueue_mutex = NULL;
// 接收队列互斥锁
SemaphoreHandle_t g_rxqueue_mutex = NULL;
// IMU数据队列互斥锁
SemaphoreHandle_t g_ble_imuqueue_mutex = NULL;

// 全局变量
uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t start_sync_cd = 0;
uint32_t current_seq = 1;

CtrlQueue<RF_Packet_t> g_tx_queue;          // ESP32发送缓冲区
CtrlQueue<RF_Packet_t> g_rx_queue;          // ESP32接收缓冲区
CtrlQueue<ImuDataFrame_t> g_imu_data_queue; // IMU数据缓冲区

// 维护当前正在广播的全局信标帧
RF_Packet_t current_beacon;
volatile bool has_valid_beacon = false;
volatile uint32_t last_beacon_time;

// 跨任务标志位与指令缓存
volatile bool has_pending_ble_cmd = false;
volatile uint8_t pending_cmd_type = 0;

std::string b_s;

// 维护Flutter应用程序发来的上一条指令
BleControlPkt_t latest_ble_signal;

// 串口复位命令检测相关变量
char serialResetCmd[4] = {0}; // 存储接收"RST"命令
uint8_t serialCmdIndex = 0;   // 命令字符索引

std::vector<DeviceInfo> connected_devices; // 设备列表
MainControllerState current_state;         // ESP32主控设备当前状态

// 定义指令队列，存放深度为 10，每个元素是 1 个字节的命令类型
QueueHandle_t rf_cmd_queue = NULL;
TaskHandle_t rf_task_handle = NULL;

// BLE 配置
#define bleServerName "ESP32-S3-RF-BLE"
// 1个主服务
#define SERVICE_UUID "91bad492-b950-4226-aa2b-4ede9fa42f59"

// 3个独立特征的 UUID
#define CONTROL_CHAR_UUID                                                      \
  "11111111-344c-4be3-ab3f-189f80dd7518" // 控制 (接收Flutter写)
#define STATUS_CHAR_UUID                                                       \
  "22222222-344c-4be3-ab3f-189f80dd7518" // 状态 (向Flutter发Notify)
#define DATA_STREAM_CHAR_UUID                                                  \
  "cba1d466-344c-4be3-ab3f-189f80dd7518" // 数据流 (向Flutter发Notify)

// 定义为全局指针，方便在主循环中调用 .notify() 发送数据
BLECharacteristic *pControlCharacteristic = nullptr;
BLECharacteristic *pStatusCharacteristic = nullptr;
BLECharacteristic *pDataStreamCharacteristic = nullptr;

// BLE服务器回调
class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) {
    if (!connected_devices.empty() &&
        current_state == ESP32_STATE_DISCONNECTED) {
      current_state = ESP32_STATE_BEACONING;
      // TODO: 告知Flutter设备已连接，并告知连接设备列表、状态等信息

    } else {
      current_state = ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED;
    }

    safe_println("BLE CONNECTED");
    // 连接后禁用广告，减少资源占用
    delay(200);
    pServer->getAdvertising()->stop();
    // 不需要主动设 MTU，等待 Flutter 调用 requestMtu(247) 即可
  };

  void onDisconnect(BLEServer *pServer) {
    current_state = ESP32_STATE_DISCONNECTED;
    safe_println("BLE DISCONNECTED");
    // 断开后重新开始广播
    delay(200);
    pServer->getAdvertising()->start();
  }
};

class ControlCharacteristicCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) {
    std::string rxValue = pCharacteristic->getValue();

    if (rxValue.length() > 0) {
      // 将接收到的原始字节流转控制结构体
      if (rxValue.length() == sizeof(BleControlPkt_t)) {
        BleControlPkt_t *ctrlPkt = (BleControlPkt_t *)rxValue.data();

        analyze_ble_ctrl(ctrlPkt);

      } else {
        safe_println("ERR:Control BLE Segment size mismatch!");
      }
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

  g_spi_mutex = xSemaphoreCreateMutex();
  if (g_spi_mutex == NULL) {
    while (1)
      ;
  }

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
  safe_println("Wireless OK");

  g_txqueue_mutex = xSemaphoreCreateMutex();
  if (g_txqueue_mutex == NULL) {
    while (1)
      ;
  }

  g_rxqueue_mutex = xSemaphoreCreateMutex();
  if (g_rxqueue_mutex == NULL) {
    while (1)
      ;
  }

  g_ble_imuqueue_mutex = xSemaphoreCreateMutex();
  if (g_ble_imuqueue_mutex == NULL) {
    while (1)
      ;
  }

  // 初始化发送缓冲区
  ctrl_queue_init(&g_tx_queue, &g_txqueue_mutex);
  ctrl_queue_init(&g_rx_queue, &g_rxqueue_mutex);
  ctrl_queue_init(&g_imu_data_queue, &g_ble_imuqueue_mutex);

  srand(millis()); // 初始化随机数发生器

  // 初始化BLE

  BLEDevice::init(bleServerName);
  BLEDevice::setMTU(247); // 必须设置最大 MTU 支持，允许底层协商达到 247 字节

  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  // 创建服务和特征
  BLEService *pService = pServer->createService(SERVICE_UUID);

  // 控制特征，只写
  pControlCharacteristic = pService->createCharacteristic(
      CONTROL_CHAR_UUID,
      BLECharacteristic::PROPERTY_WRITE |
          BLECharacteristic::PROPERTY_WRITE_NR // 允许无响应写入，速度更快
  );
  pControlCharacteristic->setCallbacks(new ControlCharacteristicCallbacks());
  // 挂载名称描述符
  // 【注意】不需要加 BLE2902，因为这个特征不向外发 Notify
  BLEDescriptor *pCtrlDesc = new BLEDescriptor((uint16_t)0x2901);
  pCtrlDesc->setValue("Control Stream");
  pControlCharacteristic->addDescriptor(pCtrlDesc);

  // 状态特征，NOTIFY Only
  pStatusCharacteristic = pService->createCharacteristic(
      STATUS_CHAR_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  pStatusCharacteristic->addDescriptor(
      new BLE2902()); // 【必须】允许客户端订阅通知
  BLEDescriptor *pStatusDesc = new BLEDescriptor((uint16_t)0x2901);
  pStatusDesc->setValue("Status Stream");
  pStatusCharacteristic->addDescriptor(pStatusDesc);

  // 数据流特征，NOTIFY Only
  pDataStreamCharacteristic = pService->createCharacteristic(
      DATA_STREAM_CHAR_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  pDataStreamCharacteristic->addDescriptor(new BLE2902()); // 【必须】
  BLEDescriptor *pDataDesc = new BLEDescriptor((uint16_t)0x2901);
  pDataDesc->setValue("IMU Data Stream");
  pDataStreamCharacteristic->addDescriptor(pDataDesc);

  pService->start();
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06);
  pAdvertising->setMinPreferred(0x12);
  pServer->getAdvertising()->start();
  safe_println("BLE OK");
  safe_println("MoCap Refined. Turn on your App and Connect:");

  // 初始化全局变量
  memset(&latest_ble_signal, 0, sizeof(latest_ble_signal));

  // 3. 创建指令队列
  rf_cmd_queue = xQueueCreate(10, sizeof(uint8_t));

  // 4. 创建射频后台任务
  // 参数：任务函数, 任务名, 堆栈大小(字节), 传递参数, 优先级(设高一点),
  // 任务句柄, 运行核心
  xTaskCreatePinnedToCore(rf_task, "RF_Task",
                          4096, // 栈空间给够，防止溢出
                          NULL,
                          5, // 优先级 5 (较高，确保微秒级时序)
                          &rf_task_handle,
                          1 // 固定在 Core 0 上运行 (Core 1 留给 WiFi/BLE)
  );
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

  // if (has_pending_ble_cmd) {
  //   has_pending_ble_cmd = false; // 清除标志
  //   uint8_t cmd_to_exec = pending_cmd_type;

  //   // 在这里执行耗时/硬件层面的操作绝对安全！
  //   switch (cmd_to_exec) {
  //   case CTRL_SIGNAL_EMERGENCY_STOP:
  //     emergency_stop();
  //     break;
  //   case CTRL_SIGNAL_RESET:
  //     boot_sensors(); // 这里的 600ms 阻塞将只阻塞 Main Loop，不会影响 BLE
  //     栈！ break;
  //   case CTRL_SIGNAL_STOP:
  //     stop_recording();
  //     break;
  //   case CTRL_SIGNAL_PAUSE:
  //     pause_recording();
  //     break;
  //   case CTRL_SIGNAL_START:
  //     start_recording();
  //     break;
  //   case CTRL_SIGNAL_RESUME:
  //     resume_recording();
  //     break;
  //   default:
  //     safe_println("Unknown BLE CMD");
  //     break;
  //   }

  //   // safe_printf("[BLE]:0x%02X\n", cmd_to_exec);
  // }
  // // 定期广播信标帧
  // unsigned long current_time = micros();
  // if (current_time - last_beacon_time >= (uint32_t)TDMA_SLOT * 1000) {
  //   last_beacon_time = current_time;

  //   // 尝试从发送队列取出最新的配置帧 (如有新的状态指令，覆盖当前信标)
  //   RF_Packet_t new_beacon;
  //   if (ctrl_queue_dequeue(&g_tx_queue, &new_beacon)) {
  //     memcpy(&current_beacon, &new_beacon, sizeof(RF_Packet_t));
  //     has_valid_beacon = true;
  //   }

  //   // 如果当前存有合法的信标帧，执行发送
  //   if (has_valid_beacon) {
  //     // 更新全局微秒级时间戳，这是所有 STM32 节点进行 TDMA 对齐的绝对基准！
  //     if (current_beacon.header.packet_type == PACKET_TYPE_CONTROL) {
  //       current_beacon.payload.ctrl.global_timestamp = micros();
  //     }
  //     switch (current_state) {
  //     case ESP32_STATE_BEACONING:
  //       b_s = "BN";
  //       break;
  //     case ESP32_STATE_RECORDING:
  //       b_s = "RC";
  //       break;
  //     case ESP32_STATE_PAUSED:
  //       b_s = "PS";
  //       break;
  //     default:
  //       b_s = "??";
  //       break;
  //     }
  //     safe_println("%s [%u]", b_s.c_str(), current_seq);
  //     // 切换模式并发送
  //     broadcast_beacon_packet(&current_beacon);
  //   }
  // }

  // // 处理Si24R1接收
  // uint8_t status = SI24R1_Read_Reg(STATUS);
  // if (status & RX_DR) {

  //   SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
  //   // 区分控制信号包和数据包
  //   RF_Packet_t *rf = (RF_Packet_t *)rx_buffer;

  //   SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志

  //   switch (rf->header.packet_type) {
  //   case PACKET_TYPE_CONTROL:
  //     ctrl_queue_enqueue(&g_rx_queue, rf);
  //     break;
  //   case PACKET_TYPE_DATA:
  //     update_device_data(rf->header.node_id, rf->payload.imu.seq_num,
  //                        rx_buffer);

  //     safe_print("Recv NodeData: ID=");
  //     safe_print(rf->payload.imu.seq_num);
  //     safe_print(", from #");
  //     safe_printf("%02X", rf->header.node_id);
  //     safe_println();
  //     ImuDataFrame_t new_imu_data;
  //     new_imu_data.node_id = rf->header.node_id;
  //     new_imu_data.imu_data = rf->payload.imu;
  //     ctrl_queue_enqueue(&g_imu_data_queue, &(new_imu_data));
  //     break;
  //   default:
  //     break;
  //   }
  // }

  // 如IMU接收队列缓存了设备个数*2个包，打包将其发送至BLE
  if (g_imu_data_queue.count >= connected_devices.size() * 2) {
    send_imu_data();
  }
}

// 添加新设备
void add_device(uint8_t device_id, uint32_t device_uid_hash) {
  if (find_device_index(device_id) == -1) {

    DeviceInfo new_device;
    new_device.device_id = device_id;
    new_device.device_uid_hash = device_uid_hash;
    new_device.last_seq = 0;
    new_device.device_state = DEVICE_STATE_OK;
    memset(new_device.latest_data, 0, PAYLOAD_SIZE);

    connected_devices.push_back(new_device);

    safe_println("Added node: 0x%02X", device_id);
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

// 辅助函数：通过 hash
// 检查设备是否已经存在（防止同一个节点多次重发请求导致重复添加）
bool is_device_exist_by_hash(uint32_t uid_hash) {
  for (const auto &node : connected_devices) {
    if (node.device_uid_hash == uid_hash)
      return true;
  }
  return false;
}

// 通过三次握手(ALOHA阶段)，自动唤醒周围的STM32从机
uint8_t boot_sensors() {
  safe_println("Starting node discovery...");

  // 1. 向传感器群发送设备发现信号 (DISCOVERY)
  RF_Packet_t syn_signal;
  memset(&syn_signal, 0, sizeof(syn_signal));
  syn_signal.header.packet_type =
      PACKET_TYPE_INITIALIZE_DISCOVERY; // 使用讨论好的宏
  syn_signal.header.node_id = 0xFE;

  // 2. 收集从机的注册请求 (带超时机制)
  const uint32_t HANDSHAKE_TIMEOUT = 1000;
  uint32_t start_time = millis();
  uint8_t valid_ack_count = 0;
  uint8_t next_available_id = 1; // 从1开始分配ID

  // 清空之前可能残留的设备列表
  connected_devices.clear();

  // 切换到发送模式并广播发现包
  broadcast_beacon_packet(&syn_signal);

  while (millis() - start_time < HANDSHAKE_TIMEOUT) {
    uint8_t status = SI24R1_Read_Reg(STATUS);
    if (status & RX_DR) {
      uint8_t rx_buffer[PAYLOAD_SIZE];
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除标志

      RF_Packet_t *rx_signal = (RF_Packet_t *)rx_buffer;
      safe_println("Got REQ");

      // 判断是否是节点的注册请求 (节点上报 UID Hash)
      if (rx_signal->header.packet_type == PACKET_TYPE_REQUEST_ID) {
        uint32_t uid_hash = rx_signal->payload.reg.uid_hash;

        // 查重：防止同一个节点发了两次导致分配两个不同ID
        if (!is_device_exist_by_hash(uid_hash)) {
          add_device(next_available_id++, uid_hash);
          valid_ack_count++;
        }
      }
    }
    // 短暂让出CPU，防止看门狗复位
    delay(1);
  }

  // 3. 创建以5个节点一分页的设备ID-UID映射表，并广播它
  uint8_t total_nodes = connected_devices.size();

  if (total_nodes > 0) {
    uint8_t total_pages = (total_nodes + 4) / 5; // 向上取整计算总页数

    // 由于没有ACK，将全套分页映射表循环广播 3 次
    for (uint8_t repeat = 0; repeat < 3; repeat++) {

      for (uint8_t page = 0; page < total_pages; page++) {
        RF_Packet_t assign_pkt;
        memset(&assign_pkt, 0, sizeof(assign_pkt));
        assign_pkt.header.packet_type = PACKET_TYPE_ASSIGN_ID;
        assign_pkt.header.node_id = 0x00;

        assign_pkt.payload.assign.total_nodes = total_nodes;
        assign_pkt.payload.assign.page_index = page;

        uint8_t start_idx = page * 5;
        uint8_t nodes_in_this_page = 0;

        // 填充本页的最多5个映射关系
        for (uint8_t i = 0; i < 5; i++) {
          if (start_idx + i < total_nodes) {
            assign_pkt.payload.assign.mapping[i].uid_hash =
                connected_devices[start_idx + i].device_uid_hash;
            assign_pkt.payload.assign.mapping[i].assigned_id =
                connected_devices[start_idx + i].device_id;
            nodes_in_this_page++;
          }
        }
        assign_pkt.payload.assign.count_in_page = nodes_in_this_page;

        // 立刻发送该页
        broadcast_beacon_packet(&assign_pkt);

        delay(3); // 稍微停顿，给STM32留出解析包的CPU时间，防止包粘连
      }
      delay(15); // 每轮完整映射发完后，停顿一下再发下一轮
    }
  }

  // 汇总结果
  safe_println("Handshake completed. Total %d nodes responded.",
               valid_ack_count);

  if (valid_ack_count > 0) {
    current_state = ESP32_STATE_BEACONING;
    // 初始化后，开始广播帧
    common_beacon();
  }

  return valid_ack_count;
}

// 查找设备在列表中的索引
int find_device_index(uint8_t device_id) {
  for (int i = 0; i < connected_devices.size(); i++) {
    if (connected_devices[i].device_id == device_id) {
      return i;
    }
  }
  return -1;
}

// 根据UID哈希查找设备在列表中的索引
int find_device_index(uint32_t device_uid_hash) {
  for (int i = 0; i < connected_devices.size(); i++) {
    if (connected_devices[i].device_uid_hash == device_uid_hash) {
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

void rf_task(void *pvParameters) {
  uint8_t incoming_cmd = 0;

  while (1) {
    // 1. 尝试从队列接收指令，最多阻塞等待 1 个 Tick (约 1 毫秒)
    // 如果这 1 毫秒内有 BLE 发来的命令，立刻执行！
    if (xQueueReceive(rf_cmd_queue, &incoming_cmd, pdMS_TO_TICKS(1)) ==
        pdPASS) {

      safe_printf("RF Task executing CMD: 0x%02X\n", incoming_cmd);

      // 执行具体的耗时硬件操作
      switch (incoming_cmd) {
      case CTRL_SIGNAL_EMERGENCY_STOP:
        emergency_stop();
        break;
      case CTRL_SIGNAL_RESET:
        boot_sensors(); // 这里的 600ms ALOHA 独占此任务，极其安全！
        break;
      case CTRL_SIGNAL_STOP:
        stop_recording();
        break;
      case CTRL_SIGNAL_PAUSE:
        pause_recording();
        break;
      case CTRL_SIGNAL_START:
        start_recording();
        break;
      case CTRL_SIGNAL_RESUME:
        resume_recording();
        break;
      }
    } else {
      // 2. 如果这 1 毫秒内没有外来指令，则执行日常的高频射频维护

      // ==========================================
      // [维护 A]: 定期发送 TDMA 同步信标
      // ==========================================
      // 定期广播信标帧
      unsigned long current_time = micros();
      if (current_time - last_beacon_time >= (uint32_t)TDMA_SLOT * 1000) {
        last_beacon_time = current_time;

        // 尝试从发送队列取出最新的配置帧 (如有新的状态指令，覆盖当前信标)
        RF_Packet_t new_beacon;
        if (ctrl_queue_dequeue(&g_tx_queue, &new_beacon)) {
          memcpy(&current_beacon, &new_beacon, sizeof(RF_Packet_t));
          has_valid_beacon = true;
        }

        // 如果当前存有合法的信标帧，执行发送
        if (has_valid_beacon) {
          // 更新全局微秒级时间戳，这是所有 STM32 节点进行 TDMA 对齐的绝对基准！
          if (current_beacon.header.packet_type == PACKET_TYPE_CONTROL) {
            current_beacon.payload.ctrl.global_timestamp = micros();
          }
          switch (current_state) {
          case ESP32_STATE_BEACONING:
            b_s = "BN";
            break;
          case ESP32_STATE_RECORDING:
            b_s = "RC";
            break;
          case ESP32_STATE_PAUSED:
            b_s = "PS";
            break;
          default:
            b_s = "??";
            break;
          }
          safe_println("%s [%u]", b_s.c_str(), current_seq);
          // 切换模式并发送
          broadcast_beacon_packet(&current_beacon);
        }
      }

      // ==========================================
      // [维护 B]: 轮询处理 Si24R1 接收 (RX)
      // ==========================================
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
          update_device_data(rf->header.node_id, rf->payload.imu.seq_num,
                             rx_buffer);

          safe_print("Recv NodeData: ID=");
          safe_print(rf->payload.imu.seq_num);
          safe_print(", from #");
          safe_printf("%02X", rf->header.node_id);
          safe_println();
          ImuDataFrame_t new_imu_data;
          new_imu_data.node_id = rf->header.node_id;
          new_imu_data.imu_data = rf->payload.imu;
          ctrl_queue_enqueue(&g_imu_data_queue, &(new_imu_data));
          break;
        default:
          break;
        }
      }
    }
  }
}

