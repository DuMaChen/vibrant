/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 1.2.2, 260227

        main.cpp

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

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

#include <assert.h>

#include <cstddef>
#include <cstdint>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static_assert(PAYLOAD_SIZE == sizeof(CtrlSignalTypedef),
              "PAYLOAD_SIZE must match CtrlSignalTypedef size!");

// 扩展设备信息结构体（替换原有结构体定义）
typedef struct {
  uint8_t device_id;                 // 设备ID
  uint32_t last_seq;                 // 最后接收的序列号
  bool is_connected;                 // 设备是否已连接
  uint8_t latest_data[PAYLOAD_SIZE]; // 最新数据包
  uint8_t unicast_addr[5];           // 单播地址
  // 新增缓存字段
  uint8_t data_cache[CACHE_SIZE][PAYLOAD_SIZE]; // 数据包缓存
  uint16_t seq_cache[CACHE_SIZE];               // 序列号缓存
  uint8_t cache_index;                          // 缓存索引（循环使用）
} DeviceInfo;

// 事件标志定义
#define BOOT_SENSORS_EVENT (1 << 0)
EventGroupHandle_t boot_sensors_event_group = NULL;
TaskHandle_t boot_sensors_task_handle = NULL;

// 全局打印互斥锁
SemaphoreHandle_t g_print_mutex = NULL;

// 全局变量
uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t start_sync_cd = 0;
uint32_t received_count = 0;
uint32_t current_seq = 1;

TxQueue g_tx_queue;                          // ESP32发送缓冲区
CtrlQueue g_ctrl_queue;                      // ESP32接收缓冲区
AckWaitCondition g_ack_waiters[MAX_DEVICES]; // 每个设备一个等待槽位
SemaphoreHandle_t g_ack_mutex;               // 保护ack_waiters
QueueHandle_t g_nak_queue;                   // NAK请求队列（用于延迟处理）
TaskHandle_t g_ack_processor_task;           // ACK处理任务句柄
TaskHandle_t g_nak_handler_task;             // NAK处理任务句柄

// 串口复位命令检测相关变量
char serialResetCmd[4] = {0}; // 存储接收"RST"命令
uint8_t serialCmdIndex = 0;   // 命令字符索引

DeviceInfo connected_devices[MAX_DEVICES]; // 设备列表
uint8_t device_count = 0;                  // 已连接设备数据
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
  // 创建boot sensor处理任务
  boot_sensors_event_group = xEventGroupCreate();
  if (boot_sensors_event_group == NULL) {
    safe_println("Failed to create event group!");
    while (1)
      ; // 初始化失败时阻塞
  }

  // 创建初始化任务
  xTaskCreatePinnedToCore(boot_sensor_task,          // 任务函数
                          "boot_sensor_task",        // 任务名称
                          4096,                      // 栈大小
                          NULL,                      // 任务参数
                          5,                         // 优先级（低于蓝牙任务）
                          &boot_sensors_task_handle, // 任务句柄
                          0                          // 运行在0
  );
  if (boot_sensors_task_handle == NULL) {
    safe_println("Failed to create sensor task!");
    while (1)
      ; // 初始化失败时阻塞
  }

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
  // 初始化ACK等待条件
  memset(g_ack_waiters, 0, sizeof(g_ack_waiters));
  g_ack_mutex = xSemaphoreCreateMutex();

  // 创建NAK请求队列（长16，每个元素大小为NakRetransmitReq）
  g_nak_queue = xQueueCreate(16, sizeof(NakRetransmitReq));

  // 创建ACK处理任务（高优先级，处理接收到的ACK分发）
  xTaskCreatePinnedToCore(ack_processor_task, "ack_processor", 4096, NULL,
                          6, 
                          &g_ack_processor_task,
                          1 // 核心1
  );

  // 创建NAK处理任务（处理重传逻辑）
  xTaskCreatePinnedToCore(nak_handler_task, "nak_handler", 4096, NULL, 5,
                          &g_nak_handler_task, 0);

  srand(millis()); // 初始化随机数发生器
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
      return;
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
  // 处理Si24R1接收
  uint8_t status = SI24R1_Read_Reg(STATUS);
  if (status & RX_DR) {
    SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
    // 区分控制信号包和数据包
    // 控制信号包判断：检查是否符合CtrlSignalTypedef结构特征
    CtrlSignalTypedef *ctrl_signal = (CtrlSignalTypedef *)rx_buffer;
    bool is_control_packet = false;
    bool is_data_packet = false;

    // 通过版本号和校验和进行初步判别
    if (ctrl_signal->version_type == VERSION_TYPE &&
        (calc_checksum(ctrl_signal) == ctrl_signal->checksum)) {
      is_control_packet = true;
    }
    if (!is_control_packet) {
      // 若不是控制信号包，则判断是否为IMU数据包
      IMU45686_DataTypedef imu;
      memcpy(&imu, rx_buffer, sizeof(IMU45686_DataTypedef));
      // 检查数据包结构正确性
      if ((imu.data_flag & 0xF0) != 0xF0) {
        // safe_println("Malformed packet, skipped");
        // 清除接收标志并跳过
        SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);
      } else {
        is_data_packet = true;
      }
    }

    if (is_control_packet) {
      // 加入控制信号处理队列，处理从机应答信号
      safe_print("!");
      ctrl_queue_enqueue(&g_ctrl_queue, ctrl_signal);
    } else if (is_data_packet) {
      IMU45686_DataTypedef *imu = (IMU45686_DataTypedef *)rx_buffer;
      // 解析数据有效性标志
      bool is_raw_valid = (imu->data_flag & 0x01) !=
                          0; // 原始数据有效（对应ICM_RAW_DATA_VALID的低3位）
      bool is_angle_valid =
          (imu->data_flag & 0x02) !=
          0; // 角度数据有效（对应ICM_YAWPITCHROLL_VALID的低3位）
      bool is_time_valid = (imu->data_flag & 0x04) !=
                           0; // 时间戳有效（对应ICM_TIME_VALID的低3位）
      // 解析数据包（假设IMU数据包包头包含设备ID和序列号）
      uint8_t device_id = imu->sensor_id;
      uint32_t imu_seq = imu->pkt_seq;

      // 原始数据或角度数据、序列号有效才更新设备数据
      if (is_raw_valid && is_angle_valid) {
        add_device(device_id); // 确保设备已在列表
        update_device_data(device_id, imu_seq, rx_buffer);

        safe_print("Received [");
        safe_print(received_count++);
        safe_print("] Sensor Data: ID=");
        safe_print(imu_seq);
        safe_print(", from #");
        safe_print(device_id);
        safe_println();
        

      } else {
        // 无效数据：使用缓存的上一个有效数据包替代
        safe_println("Invalid sensor data, using last cached data");
        add_device(device_id); // 确保设备已在列表中
        int dev_idx = find_device_index(device_id);

        if (dev_idx != -1) {
          // 获取缓存索引（当前索引的前一个位置为最近有效数据）
          uint8_t cache_idx = connected_devices[dev_idx].cache_index;
          uint8_t last_valid_idx = (cache_idx - 1 + CACHE_SIZE) % CACHE_SIZE;
          uint16_t last_valid_seq =
              connected_devices[dev_idx].seq_cache[last_valid_idx];

          // 检查缓存中是否有有效数据（假设初始序列号不为0）
          if (last_valid_seq != 0) {
            uint8_t *last_valid_data =
                connected_devices[dev_idx].data_cache[last_valid_idx];
            // 使用缓存数据更新设备（保持序列号连续性）
            update_device_data(device_id, last_valid_seq, last_valid_data);
            safe_println("Replaced with device %d's last valid data (seq: %u)",
                        device_id, last_valid_seq);
            
          } else {
            safe_println("No valid cached data available for replacement");
          }
        } else {
          safe_println("Device not found in cache, cannot replace data");
        }
      }
    }

    SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志
  }

  static uint32_t last_sync_send_time = 0; // 记录上次发送SYNC的时间
  const uint32_t SYNC_INTERVAL_MS = 500;   // SYNC信号最小发送间隔（500ms）
  bool all_devices_have_current_seq = true;
  int32_t min_sub_seq = INT32_MAX;
  bool all_sub_ahead = true;

  // 收集从机序列号信息
  for (int i = 0; i < device_count; i++) {
    if (!check_device_cache_has_seq(i, current_seq)) {
      all_devices_have_current_seq = false;
    }

    // 判断从机是否都领先主机（从机序号 > 主机序号）
    if (connected_devices[i].last_seq <= current_seq) {
      all_sub_ahead = false;
    }
    // 记录从机最小序列号（仅考虑领先的从机）
    if (connected_devices[i].last_seq > current_seq &&
        connected_devices[i].last_seq < min_sub_seq) {
      min_sub_seq = connected_devices[i].last_seq;
    }
  }

  // 情况1：所有设备都有当前序号，正常递增
  if (all_devices_have_current_seq && device_count > 0) {
    safe_println("All devices have seq: %u, sending via BLE", current_seq);
    
    if (deviceConnected) {
      for (int i = 0; i < device_count; i++) {
        uint8_t ble_data[PAYLOAD_SIZE];
        if (get_data_from_cache(i, current_seq, ble_data)) {
          rfDataCharacteristic.setValue(ble_data, PAYLOAD_SIZE);
          rfDataCharacteristic.notify();
          delay(10);
        }
      }
      safe_println("Synced data sent via BLE");
    } else {
      safe_println("BLE not connected, data not sent");
    }
    current_seq++;
  }
  // 情况2：主机落后所有从机，主动追赶
  else if (all_sub_ahead && device_count > 0 && min_sub_seq != INT32_MAX) {
    int32_t seq_diff = min_sub_seq - current_seq;
    if (seq_diff > SEQ_DIFF_THRESHOLD) {
      safe_println("Host is behind all subs. Syncing current_seq from %u to %u ",
                  current_seq, min_sub_seq);
      
      current_seq = min_sub_seq; // 直接同步到从机最小序号
    }
  }
  // 情况3：部分从机领先过多，发送SYNC（带频率限制）
  else {
    uint32_t now = millis();
    // 检查是否超过最小发送间隔
    if (now - last_sync_send_time > SYNC_INTERVAL_MS) {
      for (int i = 0; i < device_count; i++) {
        int32_t seq_diff = connected_devices[i].last_seq - current_seq;
        // 仅在从机序号 > 主机序号，且差异超阈值时发送SYNC
        if (seq_diff > SEQ_DIFF_THRESHOLD) {
          safe_println("Device %d seq diff %d > %d, sending sync signal",
                      connected_devices[i].device_id, seq_diff,
                      SEQ_DIFF_THRESHOLD);
          

          // TODO: STM32添加处理
          // CtrlSignalTypedef sync_signal;
          // memset(&sync_signal, 0, sizeof(sync_signal));
          // sync_signal.main_id = CONTROLLER_ID;
          // sync_signal.target_id = connected_devices[i].device_id;
          // sync_signal.control_signal = CTRL_SIGNAL_SYNC;
          // sync_signal.comm_flag = COMM_FLAG_URG; // 标记紧急同步
          // sync_signal.sequence_num = current_seq;
          // sync_signal.timestamp = micros();
          // sync_signal.checksum = calc_checksum(&sync_signal);

          // send_ctrl_signal(&sync_signal, "URG+SYNC signal",
          // PACKET_TYPE_CONTROL,
          //                  FLAG_EXTENDED_EMPTY,
          //                  connected_devices[i].unicast_addr);
        }
      }
      last_sync_send_time = now; // 更新最后发送时间
    }
  }

  // 短延时平衡CPU负载和响应速度
  delay(10);
  start_sync_cd = start_sync_cd > 0 ? start_sync_cd - 1 : 0;
}

uint8_t SPIx_ReadWriteByte(uint8_t data) { return hspi.transfer(data); }

// 读取寄存器
uint8_t SI24R1_Read_Reg(uint8_t reg) {
  uint8_t value;

  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(reg & 0x1F);
  value = SPIx_ReadWriteByte(SI24R1_NOP);
  digitalWrite(CSN_PIN, HIGH);

  return value;
}

// 写入寄存器
uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value) {
  uint8_t status;

  digitalWrite(CSN_PIN, LOW);
  status = SPIx_ReadWriteByte(W_REGISTER | (reg & 0x1F));
  SPIx_ReadWriteByte(value);
  digitalWrite(CSN_PIN, HIGH);

  return status;
}

// 读取数据缓冲区
uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  digitalWrite(CSN_PIN, LOW);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    *pBuf++ = SPIx_ReadWriteByte(SI24R1_NOP);
  }
  digitalWrite(CSN_PIN, HIGH);

  return status;
}

// 写入数据缓冲区
uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  digitalWrite(CSN_PIN, LOW);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    SPIx_ReadWriteByte(*pBuf++);
  }
  digitalWrite(CSN_PIN, HIGH);

  return status;
}

// 配置Si24R1
void SI24R1_Config(void) {
  digitalWrite(CE_PIN, LOW);

  // 基本配置
  SI24R1_Write_Reg(W_REGISTER | CONFIG, 0x0F);     // 开启CRC校验,开启接收模块
  SI24R1_Write_Reg(W_REGISTER | SETUP_RETR, 0x1A); // 500us +10次重传
  SI24R1_Write_Reg(W_REGISTER | FEATURE,
                   0x05); // 使能动态载荷, 使能ACK载荷, 不使能动态ACK
  SI24R1_Write_Reg(W_REGISTER | EN_AA, 0x01);     // 使能P0自动应答
  SI24R1_Write_Reg(W_REGISTER | EN_RXADDR, 0x01); // 使能P0数据通道
  SI24R1_Write_Reg(W_REGISTER | RF_CH, CHANNEL);  // 设置频道
  SI24R1_Write_Reg(W_REGISTER | RF_SETUP, 0x0F);  // 2Mbps, 0dBm

  // 设置地址
  SI24R1_Write_Buf(W_REGISTER | RX_ADDR_P0, (uint8_t *)RX_ADDRESS, 5);
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, (uint8_t *)TX_ADDRESS, 5);

  // 设置有效载荷长度
  SI24R1_Write_Reg(W_REGISTER | RX_PW_P0, PAYLOAD_SIZE);

  // 清除状态寄存器
  SI24R1_Write_Reg(W_REGISTER | STATUS, 0x70);

  // 清空FIFO
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);

  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_RX);
  digitalWrite(CSN_PIN, HIGH);

  digitalWrite(CE_PIN, HIGH);
}

// 检测Si24R1是否存在
uint8_t SI24R1_Check(void) {
  uint8_t buf[5] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
  uint8_t rbuf[5];

  // 写入测试数据
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, buf, 5);

  // 读取数据
  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, rbuf, 5);

  // 比较结果
  for (int i = 0; i < 5; i++) {
    if (buf[i] != rbuf[i]) {
      safe_print("Si24R1 check failed at byte ");
      safe_println(i);
      return 1; // 检测失败
    }
  }

  return 0; // 检测成功
}

// 发送数据包
void SI24R1_TxPacket(uint8_t *txbuf) {
  digitalWrite(CE_PIN, LOW);

  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);
  delayMicroseconds(20);

  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);

  // 写入数据
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE);

  // 启动发送（CE需要至少100us高电平）
  digitalWrite(CE_PIN, HIGH);
  delayMicroseconds(100); // 延长CE高电平时间确保发送启动
}

// 设置为发送模式并指定目标单播地址字节
void SI24R1_TX_Unicast_Mode(uint8_t *unicast_addr) {
  digitalWrite(CE_PIN, LOW);

  // 配置为发送模式
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config &= ~0x01; // PRIM_RX = 0
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 设置目标单播地址
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, unicast_addr, 5);

  // 清空发送缓冲区
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);

  // 清除状态标志位
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
  delayMicroseconds(100);
}

// 设置为接收模式
void SI24R1_RX_Mode(void) {
  digitalWrite(CE_PIN, LOW);

  // 配置为接收模式
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config |= 0x01; // PRIM_RX = 1
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 清空接收缓冲区
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_RX);
  digitalWrite(CSN_PIN, HIGH);

  // 清除状态标志位
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);

  digitalWrite(CE_PIN, HIGH);
  delayMicroseconds(100); // 等待接收模式稳定（手册要求至少30us）
}

// 设置为发送模式
void SI24R1_TX_Mode(void) {
  digitalWrite(CE_PIN, LOW);

  // 配置为发送模式
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config &= ~0x01; // PRIM_RX = 0
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 恢复TX_ADDR为初始广播地址（关键修复）
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, (uint8_t *)TX_ADDRESS, 5);

  // 清空发送缓冲区
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);

  // 清除状态标志  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
  delayMicroseconds(110);
}

// 校验和计算
uint8_t calc_checksum(const CtrlSignalTypedef *signal) {
  uint16_t sum = 0;
  const uint8_t *data = (const uint8_t *)signal;
  uint16_t total_len = sizeof(CtrlSignalTypedef);

  for (uint16_t i = 0; i < total_len; i++) {
    // 跳过checksum成员自身的字节
    if (i == offsetof(CtrlSignalTypedef, checksum)) {
      continue;
    }
    sum += data[i];
  }
  return (uint8_t)(sum & 0xFF); // 取低8位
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

  // safe_println("Before Sending:");
  // SI24R1_Print_Registers();

  SI24R1_TxPacket(tx_data);

  // 等待发送完成（保持原有逻辑）
  uint32_t tx_start = millis();
  uint8_t tx_status = 0;
  // safe_println("After Sending:");
  // SI24R1_Print_Registers();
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
  if ((tx_status & TX_DS) || (tx_status & MAX_RT)) {
    safe_println("Sent RF pkt [%d] to #%d: %s", current_seq,
                ctrl_signal->target_id, extra_info);
    
    return 0;
  } else {
    safe_println("Send RF failed [%d] to #%d: %s", current_seq,
                ctrl_signal->target_id, extra_info);
    
    // 发送失败：触发NAK机制重传发送错误的包（通过队列）
    NakRetransmitReq nak_req = {.original_seq = ctrl_signal->sequence_num,
                                .target_id = store_target,
                                .retry_count = 0,
                                .nak_sent_time = 0,
                                .nak_reason = NAK_TX_TIMEOUT,
                                .active = true};
    xQueueSend(g_nak_queue, &nak_req, 0);
    return 1;
  }
}

// 添加新设备（初始化缓存）
void add_device(uint8_t device_id) {
  if (device_count >= MAX_DEVICES) {
    safe_println("Error: Max devices limit reached!");
    return;
  }
  if (device_count < MAX_DEVICES && find_device_index(device_id) == -1) {
    connected_devices[device_count].device_id = device_id;
    connected_devices[device_count].last_seq = 0;
    connected_devices[device_count].is_connected = true;
    memset(connected_devices[device_count].latest_data, 0, PAYLOAD_SIZE);
    memset(connected_devices[device_count].unicast_addr, 0, 5);
    // 初始化缓存
    memset(connected_devices[device_count].seq_cache, 0,
           sizeof(uint16_t) * CACHE_SIZE);
    memset(connected_devices[device_count].data_cache, 0,
           sizeof(uint8_t) * CACHE_SIZE * PAYLOAD_SIZE);
    connected_devices[device_count].cache_index = 0;

    device_count++;
    safe_println("Added new device: 0x%02X, total: %d", device_id, device_count);
    
  }
}

// 通过三次握手，自动唤醒周围的STM32从机
uint8_t boot_sensors() {
  // 向传感器群发送SYN启动信号
  // 1. 发送第一次握手：SYN
  CtrlSignalTypedef syn_signal;
  memset(&syn_signal, 0, sizeof(syn_signal));
  syn_signal.main_id = CONTROLLER_ID;
  syn_signal.target_id = TARGET_BROADCAST;
  syn_signal.control_signal = CTRL_SIGNAL_START;
  syn_signal.comm_flag = COMM_FLAG_SYN;
  syn_signal.sequence_num = current_seq;
  syn_signal.timestamp = micros();
  syn_signal.alloc_id = 0;
  // reserved已通过memset清零，无需重复设置
  syn_signal.checksum = 0; // 临时清零，发送时计算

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
      safe_println("Invalid checksum: Expected 0x%02X, Got 0x%02X. Sending NAK:",
                  rx_checksum, rx_signal.checksum);
      
      // 校验和错误，发NAK重传
      NakRetransmitReq nak_req = {.original_seq = rx_signal.sequence_num,
                                  .target_id = rx_signal.main_id,
                                  .retry_count = 0,
                                  .nak_sent_time = 0,
                                  .nak_reason = NAK_RX_TIMEOUT,
                                  .active = true};
      xQueueSend(g_nak_queue, &nak_req, 0);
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
      CtrlSignalTypedef third_ack_signal;
      memset(&third_ack_signal, 0, sizeof(third_ack_signal));
      third_ack_signal.main_id = CONTROLLER_ID;
      third_ack_signal.target_id = rx_signal.main_id;
      third_ack_signal.control_signal = CTRL_SIGNAL_START;
      third_ack_signal.comm_flag = COMM_FLAG_ACK;
      third_ack_signal.sequence_num = rx_signal.sequence_num + 1;
      third_ack_signal.timestamp = micros();
      third_ack_signal.alloc_id = assigned_id;
      third_ack_signal.checksum = 0;
      third_ack_signal.checksum = calc_checksum(&third_ack_signal);

      if (current_seq != third_ack_signal.sequence_num)
        current_seq = third_ack_signal.sequence_num;

      // 按STM32提供的单播地址发送第三次握手
      send_ctrl_signal(&third_ack_signal, "ACK (Third handshake)",
                       PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
                       FLAG_VALID_SIGNAL, stm32_unicast_addr);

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

// 更新设备数据（包含缓存逻辑）
void update_device_data(uint8_t device_id, uint16_t seq, uint8_t *data) {
  int index = find_device_index(device_id);
  if (index != -1) {
    // 更新最新序列号和数据
    connected_devices[index].last_seq = seq;
    memcpy(connected_devices[index].latest_data, data, PAYLOAD_SIZE);

    // 更新缓存（循环覆盖旧数据）
    uint8_t cache_idx = connected_devices[index].cache_index;
    connected_devices[index].seq_cache[cache_idx] = seq;
    memcpy(connected_devices[index].data_cache[cache_idx], data, PAYLOAD_SIZE);

    // 更新缓存索引（循环递增）
    connected_devices[index].cache_index = (cache_idx + 1) % CACHE_SIZE;
  }
}

// 检查设备缓存中是否包含目标序列号
bool check_device_cache_has_seq(uint8_t device_idx, uint16_t target_seq) {
  if (device_idx < 0 || device_idx >= device_count)
    return false;

  for (uint8_t i = 0; i < CACHE_SIZE; i++) {
    if (connected_devices[device_idx].seq_cache[i] == target_seq) {
      return true;
    }
  }
  return false;
}

// 从设备缓存中获取目标序列号的数据
bool get_data_from_cache(uint8_t device_idx, uint16_t target_seq,
                         uint8_t *out_data) {
  if (device_idx < 0 || device_idx >= device_count)
    return false;

  for (uint8_t i = 0; i < CACHE_SIZE; i++) {
    if (connected_devices[device_idx].seq_cache[i] == target_seq) {
      memcpy(out_data, connected_devices[device_idx].data_cache[i],
             PAYLOAD_SIZE);
      return true;
    }
  }
  return false;
}

// 检查所有设备是否都有相同的序列号
bool check_all_devices_synced(uint16_t target_seq) {
  if (device_count == 0)
    return false;

  for (int i = 0; i < device_count; i++) {
    if (!connected_devices[i].is_connected ||
        connected_devices[i].last_seq != target_seq) {
      // Serial.printf("Error seq found: %u, current seq: %u",
      //                  connected_devices[i].last_seq, target_seq);
      // 
      return false;
    }
  }
  return true;
}

uint8_t reset_sensors(void) {
  CtrlSignalTypedef reset_signal;
  memset(&reset_signal, 0, sizeof(reset_signal));
  reset_signal.main_id = CONTROLLER_ID;
  reset_signal.target_id = TARGET_BROADCAST;
  reset_signal.control_signal = CTRL_SIGNAL_RESET;
  reset_signal.comm_flag = COMM_FLAG_RST;
  reset_signal.sequence_num = current_seq;
  reset_signal.timestamp = micros();
  reset_signal.alloc_id = 0;
  memset(reset_signal.reserved, 0, sizeof(reset_signal.reserved));
  reset_signal.checksum = 0; // 临时清零，发送时计算

  return control_signal_send(&reset_signal, "RESET");
}

uint8_t start_recoring(void) {
  // 发送第一次握手：PSH包（广播）
  CtrlSignalTypedef start_signal;
  memset(&start_signal, 0, sizeof(start_signal));
  start_signal.main_id = CONTROLLER_ID;
  start_signal.target_id = TARGET_BROADCAST;
  start_signal.control_signal = CTRL_SIGNAL_START;
  start_signal.comm_flag = COMM_FLAG_PSH;
  start_signal.sequence_num = current_seq;
  start_signal.timestamp = micros();
  start_signal.alloc_id = 0;
  memset(start_signal.reserved, 0, sizeof(start_signal.reserved));
  start_signal.checksum = 0;

  return control_signal_with_handshakes_send(&start_signal, "START");
}

uint8_t stop_recoring(void) {
  CtrlSignalTypedef stop_signal;
  memset(&stop_signal, 0, sizeof(stop_signal));
  stop_signal.main_id = CONTROLLER_ID;
  stop_signal.target_id = TARGET_BROADCAST;
  stop_signal.control_signal = CTRL_SIGNAL_STOP;
  stop_signal.comm_flag = COMM_FLAG_PSH;
  stop_signal.sequence_num = current_seq;
  stop_signal.timestamp = micros();
  stop_signal.alloc_id = 0;
  memset(stop_signal.reserved, 0, sizeof(stop_signal.reserved));
  stop_signal.checksum = 0; // 临时清零，发送时计算

  return control_signal_send(&stop_signal, "STOP");
}

uint8_t pause_recording(void) {
  CtrlSignalTypedef pause_signal;
  memset(&pause_signal, 0, sizeof(pause_signal));
  pause_signal.main_id = CONTROLLER_ID;
  pause_signal.target_id = TARGET_BROADCAST;
  pause_signal.control_signal = CTRL_SIGNAL_PAUSE;
  pause_signal.comm_flag = COMM_FLAG_PSH;
  pause_signal.sequence_num = current_seq;
  pause_signal.timestamp = micros();
  pause_signal.alloc_id = 0;
  memset(pause_signal.reserved, 0, sizeof(pause_signal.reserved));
  pause_signal.checksum = 0; // 临时清零，发送时计算

  return control_signal_send(&pause_signal, "PAUSE");
}

uint8_t resume_recording(void) {
  CtrlSignalTypedef resume_signal;
  memset(&resume_signal, 0, sizeof(resume_signal));
  resume_signal.main_id = CONTROLLER_ID;
  resume_signal.target_id = TARGET_BROADCAST;
  resume_signal.control_signal = CTRL_SIGNAL_RESUME;
  resume_signal.comm_flag = COMM_FLAG_PSH;
  resume_signal.sequence_num = current_seq;
  resume_signal.timestamp = micros();
  resume_signal.alloc_id = 0;
  memset(resume_signal.reserved, 0, sizeof(resume_signal.reserved));
  resume_signal.checksum = 0; // 临时清零，发送时计算

  return control_signal_with_handshakes_send(&resume_signal, "RESUME");
}

uint8_t calibrate_icm(void) {
  CtrlSignalTypedef calibrate_signal;
  memset(&calibrate_signal, 0, sizeof(calibrate_signal));
  calibrate_signal.main_id = CONTROLLER_ID;
  calibrate_signal.target_id = TARGET_BROADCAST;
  calibrate_signal.control_signal = CTRL_SIGNAL_CALIBRATE;
  calibrate_signal.comm_flag = 0x00;
  calibrate_signal.sequence_num = current_seq;
  calibrate_signal.timestamp = micros();
  calibrate_signal.alloc_id = 0;
  memset(calibrate_signal.reserved, 0, sizeof(calibrate_signal.reserved));
  calibrate_signal.checksum = 0; // 临时清零，发送时计算

  return control_signal_send(&calibrate_signal, "Calibrate");
}

uint8_t emergency_stop(void) {
  CtrlSignalTypedef emergency_signal;
  memset(&emergency_signal, 0, sizeof(emergency_signal));
  emergency_signal.main_id = CONTROLLER_ID;
  emergency_signal.target_id = TARGET_BROADCAST;
  emergency_signal.control_signal = CTRL_SIGNAL_EMERGENCY_STOP;
  emergency_signal.comm_flag = COMM_FLAG_RST;
  emergency_signal.sequence_num = current_seq;
  emergency_signal.timestamp = micros();
  emergency_signal.alloc_id = 0;
  memset(emergency_signal.reserved, 0, sizeof(emergency_signal.reserved));
  emergency_signal.checksum = 0; // 临时清零，发送时计算

  return control_signal_send(&emergency_signal, "EMERGENCY STOP");
}

// 不使用三次握手的控制信号通用发送程序
uint8_t control_signal_send(CtrlSignalTypedef *ctrl_signal, const char *msg) {
  // 1. 广播控制信号
  char *ctrl_msg = (char *)malloc(100);
  strcpy(ctrl_msg, "Signal:");
  strcat(ctrl_msg, msg);
  send_ctrl_signal(ctrl_signal, ctrl_msg, PACKET_TYPE_CONTROL,
                   FLAG_VALID_SIGNAL);
  free(ctrl_msg);

  // 2. 创建事件组用于同步
  EventGroupHandle_t ack_event_group = xEventGroupCreate();
  if (ack_event_group == NULL) {
    safe_println("Failed to create event group!");
    return 1;
  }

  // 3. 为每个已连接设备注册ACK等待
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    // 每个设备对应一个事件位：设备0 -> bit 0, 设备1 -> bit 1, ...
    EventBits_t device_bit = (1 << i);

    if (register_ack_waiter(
            i,
            ctrl_signal->sequence_num + 1, // 期望收到seq+1
            COMM_FLAG_ACK,                 // 期望ACK标志
            ctrl_signal->control_signal,   // 期望与原信号相同信号
            1200,                          // 1.2秒超时
            []() { safe_println("ACK received"); },
            false,           // 不使用三次握手
            ack_event_group, // 传递事件组
            device_bit)) {   // 传递该设备的位
      registered_count++;
    } else {
      safe_println("Failed to register waiter for device %d", i);
      
    }
  }

  if (registered_count == 0) {
    safe_println("No devices available");
    vEventGroupDelete(ack_event_group);
    return 1;
  }

  // Serial.printf("Registered %d devices for ACK waiting",
  // registered_count);
  // 

  // 4. 同步等待所有设备响应
  AckWaitResult wait_result =
      wait_for_all_acks(ack_event_group,
                        registered_count, // 等待所有已注册的设备
                        1000              // 1秒总超时
      );

  // 清理事件组
  vEventGroupDelete(ack_event_group);

  // 5. 检查结果
  if (wait_result.success_count == registered_count) {

    safe_println("Control signal completed with %d subsensors responded.",
                wait_result.success_count);
    
    return 0; // 成功
  } else {
    safe_println("Control signal incomplete: %d success, %d timeout",
                wait_result.success_count, wait_result.timeout_count);
    

    // 清理未完成的waiter
    for (int i = 0; i < device_count; i++) {
      cancel_ack_waiter(i);
    }

    return 1; // 失败
  }
}

// 使用三次握手的控制信号通用发送程序
uint8_t control_signal_with_handshakes_send(CtrlSignalTypedef *ctrl_signal,
                                            const char *msg) {
  // 1. 广播发送第一次握手
  char *first_handshake_msg = (char *)malloc(100);
  strcpy(first_handshake_msg, "1st handshake signal:");
  strcat(first_handshake_msg, msg);
  send_ctrl_signal(ctrl_signal, first_handshake_msg,
                   PACKET_TYPE_CONTROL | PACKET_TYPE_HANDSHAKES,
                   FLAG_VALID_SIGNAL);
  free(first_handshake_msg);
  current_seq++;
  // 2. 创建事件组用于同步
  EventGroupHandle_t ack_event_group = xEventGroupCreate();
  if (ack_event_group == NULL) {
    safe_println("Failed to create event group!");
    return 1;
  }

  // 3. 为每个已连接设备注册ACK等待
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    // 每个设备对应一个事件位：设备0 -> bit 0, 设备1 -> bit 1, ...
    EventBits_t device_bit = (1 << i);

    if (register_ack_waiter(
            i,
            ctrl_signal->sequence_num + 1, // 期望收到seq+1（第二次握手）
            COMM_FLAG_ACK,                 // 期望ACK标志
            ctrl_signal->control_signal,   // 期望与原信号相同的信号
            400,                           // 0.4秒超时
            []() { safe_println("Handshake completed"); },
            true,            // 使用三次握手
            ack_event_group, // 传递事件组
            device_bit)) {   // 传递该设备的位
      registered_count++;
    } else {
      safe_println("Failed to register waiter for device %d", i);
      
    }
  }

  if (registered_count == 0) {
    safe_println("No devices available for start");
    vEventGroupDelete(ack_event_group);
    return 1;
  }

  // 4. 同步等待所有设备完成三次握手
  AckWaitResult wait_result =
      wait_for_all_acks(ack_event_group,
                        registered_count, // 等待所有已注册的设备
                        1200              // 1.2秒总超时
      );

  // 清理事件组
  vEventGroupDelete(ack_event_group);

  // 5. 检查结果
  if (wait_result.success_count == registered_count) {
    safe_println("All %d devices responded. Sending final command...",
                wait_result.success_count);
    

    // 短暂延时确保所有设备都处理完第三次握手
    delay(20);

    // 发送最终启动命令（不请求ACK，避免被ack_processor处理）
    send_final_command(ctrl_signal->control_signal, msg);

    // 如为启动命令，同步序列号起点
    // if (ctrl_signal->control_signal == CTRL_SIGNAL_START) {
    //   uint32_t min_base_seq = 0xFFFF;
    //   for (int i = 0; i < device_count; i++) {
    //     if (min_base_seq > connected_devices[i].last_seq)
    //       min_base_seq = connected_devices[i].last_seq;
    //   }
    //   current_seq = min_base_seq + 3;
    // }

    safe_println("Control completed with %d subsensors responded.",
                wait_result.success_count);
    
    return 0; // 成功
  } else {
    safe_println("Control incomplete: %d success, %d timeout",
                wait_result.success_count, wait_result.timeout_count);
    

    // 清理未完成的waiter
    for (int i = 0; i < device_count; i++) {
      cancel_ack_waiter(i);
    }

    return 1; // 失败
  }
}

uint8_t send_final_command(uint8_t ctrl_signal, const char *msg) {
  // 发送最终启动命令
  current_seq++;
  for (int i = 0; i < device_count; i++) {
    CtrlSignalTypedef final_start;
    memset(&final_start, 0, sizeof(final_start));
    final_start.main_id = CONTROLLER_ID;
    final_start.target_id = connected_devices[i].device_id; // 单播目标
    final_start.control_signal = ctrl_signal;
    final_start.comm_flag = COMM_FLAG_PSH; // 保持PSH标志
    final_start.sequence_num = current_seq;
    final_start.timestamp = micros();
    final_start.checksum = calc_checksum(&final_start);
    // 使用设备的单播地址
    send_ctrl_signal(&final_start, "Final Command", PACKET_TYPE_CONTROL,
                     FLAG_VALID_SIGNAL, connected_devices[i].unicast_addr);
    delay(10); // 设备间发送间隔，避免冲突
  }

  return 1;
}

/**
 * @brief 注册一个ACK等待条件（非阻塞，支持事件组同步）
 * @param device_idx 设备索引（MAX_DEVICES-1）
 * @param expected_seq 期望的序列号
 * @param expected_comm_flag 期望的通信标志
 * @param expected_ctrl_signal 期望的控制信号
 * @param timeout_ms 超时时间
 * @param callback 收到ACK时的回调
 * @param use_handshake 是否处理三次握手
 * @param event_group 事件组句柄（用于同步通知）
 * @param event_bit 该设备对应的事件位(1 << device_idx)
 * @return true 注册成功，false 该设备已有等待任务 */
bool register_ack_waiter(uint8_t device_idx, uint8_t expected_seq,
                         uint8_t expected_comm_flag,
                         uint8_t expected_ctrl_signal, uint32_t timeout_ms,
                         void (*callback)(), bool use_handshake,
                         EventGroupHandle_t event_group, // 事件组
                         EventBits_t event_bit) {        // 事件位
  if (device_idx >= MAX_DEVICES)
    return false;

  xSemaphoreTake(g_ack_mutex, portMAX_DELAY);

  if (g_ack_waiters[device_idx].is_active) {
    xSemaphoreGive(g_ack_mutex);
    return false; // 该设备正忙
  }

  g_ack_waiters[device_idx].expected_seq_num = expected_seq;
  g_ack_waiters[device_idx].expected_comm_flag = expected_comm_flag;
  g_ack_waiters[device_idx].expected_ctrl_signal = expected_ctrl_signal;
  g_ack_waiters[device_idx].timeout_ms = timeout_ms;
  g_ack_waiters[device_idx].start_time = millis();
  g_ack_waiters[device_idx].is_active = true;
  g_ack_waiters[device_idx].callback = callback;
  g_ack_waiters[device_idx].use_handshake = use_handshake;
  g_ack_waiters[device_idx].target_device_id =
      connected_devices[device_idx].device_id;

  // 初始化事件组相关字段
  g_ack_waiters[device_idx].event_group = event_group;
  g_ack_waiters[device_idx].event_bit = event_bit;

  // 初始化结果字段
  g_ack_waiters[device_idx].received = false;
  g_ack_waiters[device_idx].received_count = 0;
  g_ack_waiters[device_idx].handshake_completed = false;
  g_ack_waiters[device_idx].timed_out = false; // 初始化为未超时

  xSemaphoreGive(g_ack_mutex);

  safe_println("ACK waiter registered for device %d (bit 0x%04X), expect seq %d",
              device_idx, (unsigned int)event_bit, expected_seq);
  
  return true;
}

/**
 * @brief 取消ACK等待（通常不需要，超时自动清理
 */
void cancel_ack_waiter(uint8_t device_idx) {
  if (device_idx >= MAX_DEVICES)
    return;
  xSemaphoreTake(g_ack_mutex, portMAX_DELAY);
  g_ack_waiters[device_idx].is_active = false;
  xSemaphoreGive(g_ack_mutex);
}

// ==================== ACK处理任务===================

void ack_processor_task(void *param) {
  while (1) {
    // 在处理接收包之前，先检查所有活跃waiter的超时状态
    uint32_t now = millis();
    xSemaphoreTake(g_ack_mutex, portMAX_DELAY);

    for (int i = 0; i < MAX_DEVICES; i++) {
      AckWaitCondition *waiter = &g_ack_waiters[i];
      if (!waiter->is_active)
        continue;

      // 检查是否超时
      if (now - waiter->start_time > waiter->timeout_ms) {
        // 超时：发送NAK重传请求
        safe_println("ACK waiter timeout for device %d, expected seq %u", i,
                    waiter->expected_seq_num);
        

        // 构建NAK重传请求
        NakRetransmitReq nak_req = {.original_seq = waiter->expected_seq_num,
                                    .target_id = waiter->target_device_id,
                                    .retry_count = 0,
                                    .nak_sent_time = now,
                                    .nak_reason = NAK_RX_TIMEOUT,
                                    .active = true};

        // 释放互斥锁后再发送NAK到队列，避免死锁
        xSemaphoreGive(g_ack_mutex);
        xQueueSend(g_nak_queue, &nak_req, 0);
        xSemaphoreTake(g_ack_mutex, portMAX_DELAY);

        // 设置事件组位，让wait_for_all_acks继续执行（避免永久阻塞）
        if (waiter->event_group != NULL) {
          xEventGroupSetBits(waiter->event_group, waiter->event_bit);
        }

        // 【关键】标记为超时完成，用于区分正常ACK和超时
        waiter->timed_out = true;

        // 标记为非活跃
        waiter->is_active = false;
      }
    }

    xSemaphoreGive(g_ack_mutex);

    // 从全局控制队列取出接收到的包（由主循环或中断放入）
    CtrlSignalTypedef rx_signal;
    bool has_packet = false;

    // 非阻塞检查控制队列
    noInterrupts();
    has_packet = ctrl_queue_dequeue(&g_ctrl_queue, &rx_signal);
    interrupts();

    if (!has_packet) {
      vTaskDelay(pdMS_TO_TICKS(1)); // 无数据时短暂休眠
      continue;
    }

    // 验证校验和
    if (calc_checksum(&rx_signal) != rx_signal.checksum) {
      safe_println("ACK processor: Invalid checksum");
      // 校验和错误，要求重传
      // NAK请求，重传被要求重传的包（通过队列）
      NakRetransmitReq nak_req = {.original_seq = rx_signal.acknowledged_seq,
                                  .target_id = rx_signal.main_id,
                                  .retry_count = 0,
                                  .nak_sent_time = 0,
                                  .nak_reason = NAK_RX_TIMEOUT,
                                  .active = true};
      xQueueSend(g_nak_queue, &nak_req, 0);
      continue;
    }

    // 区分处理
    // 三次握手包特征：packet_type == PACKET_TYPE_CONTROL
    // 需要三次握手的一般信号： start_recoring resume_recording
    // 普通ACK包特征：rx_signal.packet_type == PACKET_TYPE_CONTROL &&
    // rx_signal.comm_flag & COMM_FLAG_ACK 使用普通ACK包的信号：pause stop reset
    // emergency_stop calibrate_icm
    // boot_sensors使用的三次握手包特征:rx_signal.packet_type &
    // PACKET_TYPE_INITIALIZE && rx_signal.packet_type & PACKET_TYPE_HANDSHAKES
    // 这类握手包不进行三次握手监听

    bool is_initialize_handshake =
        (rx_signal.packet_type & PACKET_TYPE_INITIALIZE &&
         rx_signal.packet_type & PACKET_TYPE_HANDSHAKES);
    bool is_ack_packet = (rx_signal.packet_type == PACKET_TYPE_CONTROL &&
                          rx_signal.comm_flag & COMM_FLAG_ACK);
    bool is_handshake_packet = (rx_signal.packet_type & PACKET_TYPE_CONTROL &&
                                rx_signal.packet_type & PACKET_TYPE_HANDSHAKES);
    bool is_retransmit_request =
        (rx_signal.packet_type & PACKET_TYPE_NAK_RETRANSMIT_REQUEST &&
         rx_signal.flags_extended & FLAG_IS_RETRANSMIT);
    bool is_keepalive = rx_signal.packet_type & PACKET_TYPE_KEEP_ALIVE;

    // 即使没有注册ack_waiter，也常态监听初始化三次握手包和重传包
    if (is_initialize_handshake) {
      // 暂不响应初始化的三次握手
      continue;
    } else if (is_retransmit_request) {
      // 处理重传请求
      safe_println("Received [%d] NAK request for seq %d",
                  rx_signal.sequence_num, rx_signal.acknowledged_seq);
      
      // NAK请求，重传被要求重传的包（通过队列）
      NakRetransmitReq nak_req = {.original_seq = rx_signal.acknowledged_seq,
                                  .target_id = rx_signal.main_id,
                                  .retry_count = 0,
                                  .nak_sent_time = 0,
                                  .nak_reason = NAK_TX_TIMEOUT,
                                  .active = true};
      xQueueSend(g_nak_queue, &nak_req, 0);
      continue;
    } else if (is_keepalive) {
      safe_println("Received [%d] Keep-alive form device %d",
                  rx_signal.sequence_num, rx_signal.main_id);
      
      continue;
    } else {
      // 分发给ack_waiter等待者
      bool matched = false;
      xSemaphoreTake(g_ack_mutex, portMAX_DELAY);

      for (int i = 0; i < device_count; i++) {
        AckWaitCondition *waiter = &g_ack_waiters[i];
        if (!waiter->is_active)
          continue;

        // 检查是否匹配该等待者的条件
        bool comm_match = (waiter->expected_comm_flag == 0x00) ||
                          ((rx_signal.comm_flag & waiter->expected_comm_flag) ==
                           waiter->expected_comm_flag);
        bool ctrl_match =
            (waiter->expected_ctrl_signal == 0x00) ||
            ((rx_signal.control_signal & waiter->expected_ctrl_signal) ==
             waiter->expected_ctrl_signal);
        bool seq_match =
            (rx_signal.sequence_num == waiter->expected_seq_num + 1) ||
            (rx_signal.sequence_num == waiter->expected_seq_num);
        bool id_match = (rx_signal.main_id == waiter->target_device_id) ||
                        (waiter->target_device_id == TARGET_BROADCAST);

        if (comm_match && ctrl_match && seq_match && id_match) {
          // 匹配成功
          waiter->received = true;
          waiter->received_count++;
          matched = true;

          // 如果是三次握手模式，处理第二次握手并发送第三次
          if (waiter->use_handshake && is_handshake_packet &&
              (rx_signal.comm_flag & COMM_FLAG_SYN) &&
              (rx_signal.comm_flag & COMM_FLAG_ACK)) {

            safe_println("Processing 2nd handshake from device %d", i);
            

            // 提取单播地址
            uint8_t stm32_unicast_addr[5];
            memcpy(stm32_unicast_addr, rx_signal.unicast_addr, 5);

            // 更新设备单播地址
            memcpy(connected_devices[i].unicast_addr, stm32_unicast_addr, 5);

            // 确定分配的ID
            uint8_t assigned_id = connected_devices[i].device_id;

            // 构建第三次握手
            CtrlSignalTypedef third_ack;
            memset(&third_ack, 0, sizeof(third_ack));
            third_ack.main_id = CONTROLLER_ID;
            third_ack.target_id = rx_signal.main_id;
            third_ack.version_type = VERSION_TYPE;
            third_ack.control_signal = waiter->expected_ctrl_signal;
            third_ack.comm_flag = COMM_FLAG_ACK; // 纯ACK，不含SYN
            third_ack.sequence_num = rx_signal.sequence_num + 1;
            third_ack.timestamp = micros();
            third_ack.alloc_id = assigned_id;
            current_seq = rx_signal.sequence_num + 1;

            // 【关键】发送第三次握手前释放互斥锁，避免死锁
            xSemaphoreGive(g_ack_mutex);

            delay(1);
            // 发送第三次握手
            send_ctrl_signal(&third_ack, "ACK (3rd handshake)",
                             PACKET_TYPE_CONTROL | PACKET_TYPE_HANDSHAKES,
                             FLAG_VALID_SIGNAL, stm32_unicast_addr);

            safe_println("3rd handshake sent to device %d (ID 0x%02X)", i,
                        assigned_id);
            

            // 重新获取互斥锁更新状态
            xSemaphoreTake(g_ack_mutex, portMAX_DELAY);

            // 标记三次握手完成
            waiter->handshake_completed = true;

            // 【关键】设置事件组位，通知等待者
            if (waiter->event_group != NULL) {
              xEventGroupSetBits(waiter->event_group, waiter->event_bit);
            }

            // 执行回调
            if (waiter->callback) {
              waiter->callback();
            }

            // 标记为非活跃（三次握手已完成）
            waiter->is_active = false;

            xSemaphoreGive(g_ack_mutex);
            break; // 一个包只匹配一个等待者
          }

          // 处理普通ACK（非握手包，但带有ACK标志）
          else if (is_ack_packet && !is_handshake_packet) {
            safe_println("Regular ACK from device %d", i);
            

            // 执行回调
            if (waiter->callback) {
              waiter->callback();
            }

            // 设置事件组位
            if (waiter->event_group != NULL) {
              xEventGroupSetBits(waiter->event_group, waiter->event_bit);
            }

            // 标记为非活跃
            waiter->is_active = false;

            xSemaphoreGive(g_ack_mutex);
            break;
          }

          xSemaphoreGive(g_ack_mutex);
          break; // 一个包只匹配一个等待者
        }
      }

      if (!matched) {
        xSemaphoreGive(g_ack_mutex);
        safe_println("Unmatched ACK from 0x%02X, seq %u", rx_signal.main_id,
                    rx_signal.sequence_num);
        
      }
    }
  }
}
// ==================== NAK处理任务 ====================

void nak_handler_task(void *param) {
  NakRetransmitReq nak_req;
  while (1) {
    // 等待NAK请求（阻塞）
    if (xQueueReceive(g_nak_queue, &nak_req, portMAX_DELAY) == pdTRUE) {
      if (!nak_req.active)
        continue;

      safe_println("Preparing NAK for seq %u, target 0x%02X, retry %d",
                  nak_req.original_seq, nak_req.target_id, nak_req.retry_count);
      

      if (nak_req.nak_reason == NAK_TX_TIMEOUT) {
        // 从发送缓冲区查找原包
        uint8_t original_data[PAYLOAD_SIZE];
        uint32_t original_timestamp;
        uint8_t original_target;

        if (!tx_queue_get_by_seq(&g_tx_queue, nak_req.original_seq,
                                 original_data, &original_timestamp,
                                 &original_target)) {
          safe_println("NAK: Original packet not found in tx_queue");
          safe_println("Available seqs in queue: ");
          uint16_t idx = g_tx_queue.tail;
          while (idx != g_tx_queue.head) {
            safe_println("%u ", g_tx_queue.seq_num[idx]);
            idx = (idx + 1) % TX_QUEUE_SIZE;
          }
          continue;
        }

        // 解析原包
        CtrlSignalTypedef *orig_pkt = (CtrlSignalTypedef *)original_data;

        // 构造NAK包（复制原包信息，修改标志）
        CtrlSignalTypedef nak_packet;
        memcpy(&nak_packet, orig_pkt, sizeof(CtrlSignalTypedef));
        // 设置NAK标志
        nak_packet.comm_flag |=
            COMM_FLAG_TIMEOUT; // 按位与添加TIMEOUT标签（目前没有用）
        nak_packet.timestamp = micros();
        // 序列号沿用旧包
        nak_packet.acknowledged_seq =
            nak_req.original_seq + 1; // 期望收到的包填原序列号+1
        nak_packet.ttl--;             // TTL-1

        // 确定发送地址
        uint8_t *send_addr = NULL;
        uint8_t unicast_addr[5];

        if (original_target == TARGET_BROADCAST) {
          send_addr = NULL; // 广播
        } else {
          // 查找设备的单播地址
          int dev_idx = find_device_index(original_target);
          if (dev_idx != -1) {
            memcpy(unicast_addr, connected_devices[dev_idx].unicast_addr, 5);
            send_addr = unicast_addr;
          } else {
            send_addr = NULL; // 回退到广播
          }
        }

        // 发送NAK，应该仍然被STM32视为正常包
        safe_println("Sending NAK for seq %u", nak_req.original_seq);
        
        send_ctrl_signal(&nak_packet, "NAK retransmit", nak_packet.packet_type,
                         FLAG_VALID_SIGNAL, send_addr);

        // 更新重试计数
        nak_req.retry_count++;
        nak_req.nak_sent_time = millis();

        // 如果重试次数未达上限，重新加入队列等待下次（简化：这里只处理一次）
        if (nak_req.retry_count < 4) {
          // 实际应该设置定时器检查是否收到对NAK的响应
          // 简化：延迟后检查，如果没有收到响应再次重试
          delay(30); // 等待响应
                     // 检查是否收到响应的逻辑...
        } else {
          // 调试：直接设置不再重传
          nak_req.active = false;
          continue;
        }
      } else if (nak_req.nak_reason == NAK_RX_TIMEOUT) {
        // STM32发来的包有误，要求STM32重传
        // 设置NAK标志
        CtrlSignalTypedef nak_request;
        memset(&nak_request, 0, sizeof(nak_request));
        nak_request.main_id = CONTROLLER_ID;
        nak_request.target_id = nak_req.target_id;
        nak_request.sequence_num = current_seq;
        nak_request.acknowledged_seq = nak_req.original_seq;
        nak_request.control_signal = CTRL_SIGNAL_SYNC;
        nak_request.comm_flag = COMM_FLAG_TIMEOUT; // TIMEOUT标签（目前没有用）
        nak_request.timestamp = micros();

        // 确定发送地址
        uint8_t *send_addr = NULL;
        uint8_t unicast_addr[5];

        // 查找设备的单播地址
        int dev_idx = find_device_index(nak_req.target_id);
        if (dev_idx != -1) {
          memcpy(unicast_addr, connected_devices[dev_idx].unicast_addr, 5);
          send_addr = unicast_addr;
        } else {
          send_addr = NULL; // 回退到广播
        }

        // 发送NAK请求
        safe_println("Sending NAK for seq %u", nak_req.original_seq);
        
        send_ctrl_signal(&nak_request, "NAK Request",
                         PACKET_TYPE_NAK_RETRANSMIT_REQUEST, FLAG_IS_RETRANSMIT,
                         send_addr);

        // 更新重试计数
        nak_req.retry_count++;
        nak_req.nak_sent_time = millis();

        // 如果重试次数未达上限，重新加入队列等待下次（简化：这里只处理一次）
        if (nak_req.retry_count < 4) {
          // 实际应该设置定时器检查是否收到对NAK的响应
          // 简化：延迟后检查，如果没有收到响应再次重试
          delay(100); // 等待响应
                      // 检查是否收到响应的逻辑...
        } else {
          // 调试：直接设置不再重传
          nak_req.active = false;
          break;
        }
      }
    }
  }
}

/**
 * @brief 同步等待所有设备的ACK完成（三次握手完成）
 * @param event_group 事件组句柄
 * @param device_count 设备数量
 * @param timeout_ms 最大等待时间
 * @return AckWaitResult 包含成功/超时统计
 */
AckWaitResult wait_for_all_acks(EventGroupHandle_t event_group,
                                uint8_t expected_device_count,
                                uint32_t timeout_ms) {
  AckWaitResult result = {0, 0, 0};
  uint32_t start_time = millis();

  // 计算需要等待的所有位
  EventBits_t all_bits = 0;
  for (int i = 0; i < expected_device_count; i++) {
    all_bits |= (1 << i);
  }

  safe_println("Waiting for %d devices, bits 0x%04X, timeout %d ms",
              expected_device_count, (unsigned int)all_bits, timeout_ms);
  

  // 等待所有位被设置或超时
  EventBits_t received_bits =
      xEventGroupWaitBits(event_group,
                          all_bits, // 等待这些位
                          pdTRUE,   // 退出时清除位
                          pdTRUE,   // 等待所有位（AND关系）
                          pdMS_TO_TICKS(timeout_ms));

  result.elapsed_ms = millis() - start_time;

  // 【修复】正确统计结果：检查每个waiter的timed_out状态
  xSemaphoreTake(g_ack_mutex, portMAX_DELAY);
  for (int i = 0; i < expected_device_count; i++) {
    EventBits_t device_bit = (1 << i);
    if (received_bits & device_bit) {
      // 检查该waiter是否超时
      if (g_ack_waiters[i].timed_out) {
        result.timeout_count++;
        safe_println("Device %d: TIMEOUT (NAK sent)", i);
      } else {
        result.success_count++;
        safe_println("Device %d: SUCCESS (ACK received)", i);
      }
    } else {
      // 事件组位未被设置，也算超时
      result.timeout_count++;
      safe_println("Device %d: TIMEOUT (no response)", i);
    }
  }
  xSemaphoreGive(g_ack_mutex);

  safe_println("ACK wait completed: %d success, %d timeout, elapsed %d ms",
              result.success_count, result.timeout_count, result.elapsed_ms);
  

  return result;
}

uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp,
                     uint8_t optional_alloc_id = 0x00) {
  // 发送BLE ACK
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

// ==================== 发送缓冲区操作函数 ====================

void tx_queue_init(TxQueue *q) {
  q->head = 0;
  q->tail = 0;
  q->count = 0;
}

bool tx_queue_put(TxQueue *q, const uint8_t *data, uint32_t seq,
                  uint32_t timestamp, uint8_t target_id) {
  if (q->count >= TX_QUEUE_SIZE) {
    // 队列满，移除最旧的
    q->tail = (q->tail + 1) % TX_QUEUE_SIZE;
    q->count--;
  }
  uint16_t idx = q->head;
  memcpy(q->data[idx], data, PAYLOAD_SIZE);
  q->seq_num[idx] = seq;
  q->timestamp[idx] = timestamp;
  q->target_id[idx] = target_id;
  q->head = (q->head + 1) % TX_QUEUE_SIZE;
  q->count++;
  return true;
}

bool tx_queue_get_by_seq(TxQueue *q, uint32_t seq, uint8_t *out_data,
                         uint32_t *out_timestamp, uint8_t *out_target_id) {
  uint16_t idx = q->tail;
  while (idx != q->head) {
    if (q->seq_num[idx] == seq) {
      memcpy(out_data, q->data[idx], PAYLOAD_SIZE);
      if (out_timestamp)
        *out_timestamp = q->timestamp[idx];
      if (out_target_id)
        *out_target_id = q->target_id[idx];
      return true;
    }
    idx = (idx + 1) % TX_QUEUE_SIZE;
  }
  return false;
}

void tx_queue_remove_oldest(TxQueue *q) {
  if (q->count > 0) {
    q->tail = (q->tail + 1) % TX_QUEUE_SIZE;
    q->count--;
  }
}

// 初始化队列
void ctrl_queue_init(CtrlQueue *queue) { memset(queue, 0, sizeof(CtrlQueue)); }

// 非阻塞入队（队列满则丢弃）
bool ctrl_queue_enqueue(CtrlQueue *queue, const CtrlSignalTypedef *signal) {
  noInterrupts(); // 禁止中断保证操作原子性
  if (queue->count >= CTRL_QUEUE_SIZE) {
    interrupts();
    safe_println("Control queue full, dropping packet");
    return false;
  }
  queue->buffer[queue->tail] = *signal;
  queue->tail = (queue->tail + 1) % CTRL_QUEUE_SIZE;
  queue->count++;
  interrupts();
  return true;
}

// 非阻塞出队（队列为空则返回false）
bool ctrl_queue_dequeue(CtrlQueue *queue, CtrlSignalTypedef *signal) {
  noInterrupts();
  if (queue->count == 0) {
    interrupts();
    return false;
  }
  *signal = queue->buffer[queue->head];
  queue->head = (queue->head + 1) % CTRL_QUEUE_SIZE;
  queue->count--;
  interrupts();
  return true;
}

// 打印32字节的数据包，辅助方法
void print_rf_packet(const uint8_t *signal) {
  noInterrupts();
  for (int i = 0; i < PAYLOAD_SIZE; i++) {
    safe_println("%02X ", signal[i]);
  }
   // 加上换行便于阅读
  interrupts();
}

void SI24R1_Print_Status(uint8_t status) {
  safe_println("RX_DR:%s TX_DS:%s MAX_RT:%s RX_P_NO:%d TX_FULL:%s",
              (status & RX_DR) ? "1" : "0", (status & TX_DS) ? "1" : "0",
              (status & MAX_RT) ? "1" : "0", (status >> 1) & 0x07,
              (status & 0x01) ? "1" : "0");
  
}

// FOR TEST: 打印所有寄存器
void SI24R1_Print_Registers(void) {
  safe_println("CONFIG: 0x%02X", SI24R1_Read_Reg(CONFIG));
  safe_println("EN_AA: 0x%02X", SI24R1_Read_Reg(EN_AA));
  safe_println("EN_RXADDR: 0x%02X", SI24R1_Read_Reg(EN_RXADDR));
  safe_println("SETUP_RETR: 0x%02X", SI24R1_Read_Reg(SETUP_RETR));
  safe_println("RF_CH: 0x%02X", SI24R1_Read_Reg(RF_CH));
  safe_println("RF_SETUP: 0x%02X", SI24R1_Read_Reg(RF_SETUP));
  safe_println("STATUS: 0x%02X", SI24R1_Read_Reg(STATUS));
  safe_println("OBSERVE_TX: 0x%02X", SI24R1_Read_Reg(OBSERVE_TX));
  safe_println("FIFO_STATUS: 0x%02X", SI24R1_Read_Reg(FIFO_STATUS));

  uint8_t addr[5];
  SI24R1_Read_Buf(R_REGISTER | RX_ADDR_P0, addr, 5);
  safe_println("RX_ADDR_P0: %02X %02X %02X %02X %02X", addr[0], addr[1], addr[2],
              addr[3], addr[4]);
  

  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, addr, 5);
  safe_println("TX_ADDR: %02X %02X %02X %02X %02X", addr[0], addr[1], addr[2],
              addr[3], addr[4]);
  

  safe_println("RX_PW_P0: 0x%02X", SI24R1_Read_Reg(RX_PW_P0));
  
}

// 启动boot_sensors函数
void boot_sensor_task(void *param) {
  while (1) {
    // 等待事件触发（永久阻塞）
    EventBits_t bits =
        xEventGroupWaitBits(boot_sensors_event_group, BOOT_SENSORS_EVENT,
                            pdTRUE,       // 自动清除事件位
                            pdFALSE,      // 不需要等待所有位
                            portMAX_DELAY // 永久等待
        );

    // 检测到启动事件
    if (bits & BOOT_SENSORS_EVENT) {
      boot_sensors(); // 在独立任务中执行耗时操作
    }
  }
}

// ==================== 线程安全的打印函数====================

// 字符串版本 - 基础实现
void safe_print(const char *str) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.print(str);
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.print(str);
  }
}

// 整数版本
void safe_print(int n) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.print(n); // ✅ 直接调用底层方法
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.print(n); // ✅ 直接调用底层方法
  }
}

void safe_println() {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.println();
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.println();
  }
}

// 字符串版本 - 基础实现
// void safe_println(const char *str) {
//   if (g_print_mutex != NULL) {
//     xSemaphoreTake(g_print_mutex, portMAX_DELAY);
//     Serial.println(str);
//     xSemaphoreGive(g_print_mutex);
//   } else {
//     Serial.println(str);
//   }
// }

void safe_println(int n) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.println(n);
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.println(n);
  }
}

/**
 * @brief 线程安全的println函数（格式化版本，带换行）
 * @param format 格式化字符串
 * @param ... 可变参数
 */
void safe_println(const char *format, ...) {
  char buffer[256];  // 缓冲区用于格式化字符串
  va_list args;
  
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);

    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.println(buffer);

    xSemaphoreGive(g_print_mutex);
  } else {
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.println(buffer);
  }
}

/**
 * @brief 线程安全的printf函数（支持格式化输出）
 * @param format 格式化字符串
 * @param ... 可变参数
 */
void safe_printf(const char *format, ...) {
  char buffer[256];  // 缓冲区用于格式化字符串
  va_list args;
  
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);

    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.print(buffer);

    xSemaphoreGive(g_print_mutex);
  } else {
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.print(buffer);
  }
}
