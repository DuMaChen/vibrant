/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 1.1.1, 260128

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
#include <cstdint>
#include <stddef.h> // 需包含此头文件以使用offsetof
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
EventGroupHandle_t sensor_event_group = NULL;
TaskHandle_t sensor_task_handle = NULL;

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
char serialResetCmd[4] = {0}; // 存储接收的"RST"命令
uint8_t serialCmdIndex = 0;   // 命令字符索引

DeviceInfo connected_devices[MAX_DEVICES]; // 设备列表
uint8_t device_count = 0;                  // 已连接设备数量

bool unordered = false;
bool is_initialized = false;

// BLE 配置
#define bleServerName "ESP32-S3-RF-BLE"
#define SERVICE_UUID "91bad492-b950-4226-aa2b-4ede9fa42f59"
#define RF_DATA_CHARACTERISTIC_UUID "cba1d466-344c-4be3-ab3f-189f80dd7518"

bool deviceConnected = false;
BLECharacteristic
    rfDataCharacteristic(RF_DATA_CHARACTERISTIC_UUID,
                         BLECharacteristic::PROPERTY_READ |
                             BLECharacteristic::PROPERTY_WRITE |
                             BLECharacteristic::PROPERTY_NOTIFY |
                             BLECharacteristic::PROPERTY_INDICATE);

// BLE服务器回调
class MyServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) {
    deviceConnected = true;
    USBSerial.println("BLE CONNECTED");
    // 连接后禁用广告，减少资源占用
    delay(200);
    pServer->getAdvertising()->stop();
  };

  void onDisconnect(BLEServer *pServer) {
    deviceConnected = false;
    USBSerial.println("BLE DISCONNECTED");
    // 断开后重新开始广告
    delay(200);
    pServer->getAdvertising()->start();
  }
};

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
  USBSerial.begin(115200);
  USBSerial.printf("P.VibrantMotion, ESP32-S3 Unit, Ver %02X", VERSION_TYPE);

  // 初始化Si24R1
  pinMode(CE_PIN, OUTPUT);
  pinMode(CSN_PIN, OUTPUT);
  digitalWrite(CE_PIN, LOW);
  digitalWrite(CSN_PIN, HIGH);

  hspi.begin(HSPI_SCK, HSPI_MISO, HSPI_MOSI, CSN_PIN);
  hspi.setBitOrder(MSBFIRST);
  hspi.setDataMode(SPI_MODE0);
  hspi.setFrequency(1000000); // 降低到1MHz，提高稳定性

  sensor_event_group = xEventGroupCreate();
  if (sensor_event_group == NULL) {
    USBSerial.println("Failed to create event group!");
    while (1)
      ; // 初始化失败时阻塞
  }

  // 创建传感器处理任务
  xTaskCreatePinnedToCore(sensor_task,         // 任务函数
                          "boot_sensor_task",  // 任务名称
                          4096,                // 栈大小（增大到4096字节）
                          NULL,                // 任务参数
                          5,                   // 优先级（低于蓝牙任务）
                          &sensor_task_handle, // 任务句柄
                          0                    // 运行在核心0
  );
  if (sensor_task_handle == NULL) {
    USBSerial.println("Failed to create sensor task!");
    while (1)
      ; // 初始化失败时阻塞
  }

  if (SI24R1_Check()) {
    USBSerial.println("Si24R1 not detected! Check wiring.");
    while (1)
      ;
  }
  SI24R1_Config();
  SI24R1_RX_Mode();
  USBSerial.println("Si24R1 initialized");

  // 初始化发送缓冲区
  tx_queue_init(&g_tx_queue);
  ctrl_queue_init(&g_ctrl_queue);
  // 初始化ACK等待条件
  memset(g_ack_waiters, 0, sizeof(g_ack_waiters));
  g_ack_mutex = xSemaphoreCreateMutex();

  // 创建NAK请求队列（长度16，每个元素大小为NakRetransmitReq）
  g_nak_queue = xQueueCreate(16, sizeof(NakRetransmitReq));

  // 创建ACK处理任务（高优先级，处理接收到的ACK分发）
  xTaskCreatePinnedToCore(ack_processor_task, "ack_processor", 4096, NULL,
                          6, // 高于sensor_task
                          &g_ack_processor_task,
                          0 // 核心0
  );

  // 创建NAK处理任务（处理重传逻辑）
  xTaskCreatePinnedToCore(nak_handler_task, "nak_handler", 4096, NULL, 5,
                          &g_nak_handler_task, 0);

  srand(millis());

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
  USBSerial.println("BLE initialized.");
}

void loop() {
  // 处理串口复位命令
  if (USBSerial.available() > 0) {
    char c = USBSerial.read();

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
        USBSerial.println("Received reset command, restarting...");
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

    // 通过版本号和校验和进行初步判断
    if (ctrl_signal->version_type == VERSION_TYPE &&
        (calc_checksum(ctrl_signal) == ctrl_signal->checksum)) {
      is_control_packet = true;
    }
    if (!is_control_packet) {
      // 若不是控制信号包，则判断是否为IMU数据包
      IMU45686_DataTypedef imu;
      memcpy(&imu, rx_buffer, sizeof(IMU45686_DataTypedef));
      // 检查数据包结构正确性（高4位是否为全1）
      if ((imu.data_flag & 0xF0) != 0xF0) {
        // USBSerial.println("Malformed packet, skipped");
        // 清除接收标志并跳过处理
        SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);
      } else {
        is_data_packet = true;
      }
    }

    if (is_control_packet) {
      // 处理从机应答信号
      ctrl_queue_enqueue(&g_ctrl_queue, ctrl_signal);
    } else if (is_data_packet) {
      IMU45686_DataTypedef *imu = (IMU45686_DataTypedef *)rx_buffer;
      // 解析数据有效性标志（低3位）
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
        add_device(device_id); // 确保设备已在列表中
        update_device_data(device_id, imu_seq, rx_buffer);

        USBSerial.print("\nReceived [");
        USBSerial.print(received_count++);
        USBSerial.print("] Sensor Data: ID=");
        USBSerial.print(imu_seq);
        USBSerial.print(", from device: [");
        USBSerial.print(device_id);
        USBSerial.println("] ");

      } else {
        // 无效数据：使用缓存的上一个有效数据包替代
        USBSerial.println("Invalid sensor data, using last cached data");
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
            USBSerial.printf(
                "Replaced with device %d's last valid data (seq: %u)\n",
                device_id, last_valid_seq);
          } else {
            USBSerial.println("No valid cached data available for replacement");
          }
        } else {
          USBSerial.println("Device not found in cache, cannot replace data");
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
    USBSerial.printf("\nAll devices have seq: %u, sending via BLE\n",
                     current_seq);
    if (deviceConnected) {
      for (int i = 0; i < device_count; i++) {
        uint8_t ble_data[PAYLOAD_SIZE];
        if (get_data_from_cache(i, current_seq, ble_data)) {
          rfDataCharacteristic.setValue(ble_data, PAYLOAD_SIZE);
          rfDataCharacteristic.notify();
          delay(10);
        }
      }
      USBSerial.println("Synced data sent via BLE");
    } else {
      USBSerial.println("BLE not connected, data not sent");
    }
    current_seq++;
  }
  // 情况2：主机落后所有从机，主动追赶
  else if (all_sub_ahead && device_count > 0 && min_sub_seq != INT32_MAX) {
    int32_t seq_diff = min_sub_seq - current_seq;
    if (seq_diff > SEQ_DIFF_THRESHOLD) {
      USBSerial.printf(
          "Host is behind all subs. Syncing current_seq from %u to %u \n",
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
          USBSerial.printf("Device %d seq diff %d > %d, sending sync signal\n",
                           connected_devices[i].device_id, seq_diff,
                           SEQ_DIFF_THRESHOLD);

          CtrlSignalTypedef sync_signal;
          memset(&sync_signal, 0, sizeof(sync_signal));
          sync_signal.main_id = CONTROLLER_ID;
          sync_signal.target_id = connected_devices[i].device_id;
          sync_signal.control_signal = CTRL_SIGNAL_SYNC;
          sync_signal.comm_flag = COMM_FLAG_URG; // 标记紧急同步
          sync_signal.sequence_num = current_seq;
          sync_signal.timestamp = micros();
          sync_signal.checksum = calc_checksum(&sync_signal);

          send_ctrl_signal(&sync_signal, "URG+SYNC signal",
                           connected_devices[i].unicast_addr);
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
  SPIx_ReadWriteByte(reg & 0x1F); // 只取低5位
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
  SI24R1_Write_Reg(W_REGISTER | CONFIG, 0x0F);     // 开启CRC校验,开启接收模式
  SI24R1_Write_Reg(W_REGISTER | SETUP_RETR, 0x1A); // 500us +10次重试
  SI24R1_Write_Reg(W_REGISTER | FEATURE, 0x07);    // 启用所有功能
  SI24R1_Write_Reg(W_REGISTER | EN_AA, 0x01);      // 使能P0自动应答
  SI24R1_Write_Reg(W_REGISTER | EN_RXADDR, 0x01);  // 使能P0数据通道
  SI24R1_Write_Reg(W_REGISTER | RF_CH, CHANNEL);   // 设置频道
  SI24R1_Write_Reg(W_REGISTER | RF_SETUP, 0x0F);   // 2Mbps, 0dBm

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
      USBSerial.print("Si24R1 check failed at byte ");
      USBSerial.println(i);
      return 1; // 检测失败
    }
  }

  return 0; // 检测成功
}

// 发送数据包
void SI24R1_TxPacket(uint8_t *txbuf) {
  digitalWrite(CE_PIN, LOW);

  // 写入数据
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE);

  // 启动发送（CE需要至少10us高电平）
  digitalWrite(CE_PIN, HIGH);
  delayMicroseconds(100); // 延长CE高电平时间确保发送启动
}

// 设置为发送模式并指定目标单播地址（5字节）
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

  // 清除状态标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
  delayMicroseconds(130);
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

  // 清除状态标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);

  digitalWrite(CE_PIN, HIGH);
  delayMicroseconds(130); // 等待接收模式稳定（手册要求至少130us）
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

  // 清除状态标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
  delayMicroseconds(130);
}

// 校验和计算函数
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
                         uint8_t *unicast_addr = NULL) {
  // 计算校验和
  ctrl_signal->version_type = VERSION_TYPE;
  ctrl_signal->ttl = 3;
  ctrl_signal->packet_type = 0x00;
  uint8_t checksum = calc_checksum(ctrl_signal);
  ctrl_signal->checksum = checksum;

  uint8_t tx_data[PAYLOAD_SIZE] = {0};
  memcpy(tx_data, ctrl_signal, sizeof(CtrlSignalTypedef));

  // 【关键】存入发送缓冲区，用于可能的NAK重传
  // 确定目标ID：如果是广播用0xFF，否则用target_id
  uint8_t store_target =
      (unicast_addr == NULL) ? TARGET_BROADCAST : ctrl_signal->target_id;
  tx_queue_put(&g_tx_queue, tx_data, ctrl_signal->sequence_num,
               ctrl_signal->timestamp, store_target);

  // 调试：打印发送的数据包
  // USBSerial.printf("\r\n  Pkt to be sent:");
  // print_rf_packet((uint8_t *)ctrl_signal);
  // delayMicroseconds(40);

  // 根据地址类型选择发送模式（单播/广播）
  if (unicast_addr != NULL) {
    SI24R1_TX_Unicast_Mode(unicast_addr); // 单播模式
  } else {
    SI24R1_TX_Mode(); // 原广播模式
  }

  // USBSerial.printf("\r\n  Before Sending:");
  // SI24R1_Print_Registers();

  SI24R1_TxPacket(tx_data);

  // 等待发送完成（保持原有逻辑）
  uint32_t tx_start = millis();
  uint8_t tx_status = 0;
  // USBSerial.printf("\r\n  After Sending:");
  // SI24R1_Print_Registers();
  while (1) {
    tx_status = SI24R1_Read_Reg(STATUS);
    if (tx_status & (TX_DS | MAX_RT)) {
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
      break;
    }
    if (millis() - tx_start > 500) {
      USBSerial.print("TX Timeout! ");
      break;
    }
    delayMicroseconds(80);
  }

  // 清空发送FIFO并切回接收模式（保持原有逻辑）
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);
  SI24R1_RX_Mode();

  // 状态判断（保持原有逻辑）
  if ((tx_status & TX_DS) || (tx_status & MAX_RT)) {
    USBSerial.printf("Sent RF pkt [%d]: %s\n", current_seq++, extra_info);
    return 0;
  } else {
    USBSerial.printf("Send RF failed [%d]: %s\n", current_seq++, extra_info);
    // 【新增】发送失败也触发NAK机制（通过队列）
    NakRetransmitReq nak_req = {.original_seq = ctrl_signal->sequence_num,
                                .target_id = store_target,
                                .retry_count = 0,
                                .nak_sent_time = 0,
                                .active = true};
    xQueueSend(g_nak_queue, &nak_req, 0);
    return 1;
  }
}

// 添加新设备（初始化缓存）
void add_device(uint8_t device_id) {
  if (device_count >= MAX_DEVICES) {
    USBSerial.println("Error: Max devices limit reached!");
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
    USBSerial.printf("Added new device: 0x%02X, total: %d\n", device_id,
                     device_count);
  }
}

uint8_t boot_sensors() {

  // 向传感器群发送SYN启动信号
  // 1. 发送第一次握手：SYN包
  CtrlSignalTypedef syn_signal;
  memset(&syn_signal, 0, sizeof(syn_signal)); // 先整体清零
  syn_signal.main_id = CONTROLLER_ID;
  syn_signal.target_id = TARGET_BROADCAST;
  syn_signal.control_signal = CTRL_SIGNAL_START;
  syn_signal.comm_flag = COMM_FLAG_SYN;
  syn_signal.sequence_num = current_seq++;
  syn_signal.timestamp = micros();
  syn_signal.alloc_id = 0;
  // reserved已通过memset清零，无需重复设置
  syn_signal.checksum = 0; // 临时清零，发送时计算

  // 发送SYN包
  send_ctrl_signal(&syn_signal, "SYN (First handshake)");
  const uint32_t syn_seq = syn_signal.sequence_num; // 记录SYN序列号

  // 2. 初始化ACK收集变量
  const uint32_t HANDSHAKE_TIMEOUT = 600; // 超时时间
  const uint32_t start_time = millis();
  uint8_t next_available_id = 1; // 从1开始分配ID（0为广播/未分配）

  CtrlQueue ack_queue;
  ctrl_queue_init(&ack_queue); // 初始化队列
  uint8_t valid_ack_count = 0; // 有效从机计数

  // 3. 等待从机ACK（第二次握手）
  while (millis() - start_time < HANDSHAKE_TIMEOUT) {
    volatile uint8_t status = SI24R1_Read_Reg(STATUS);
    if (status & RX_DR) {
      uint8_t rx_buf[PAYLOAD_SIZE];
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buf, PAYLOAD_SIZE);
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);

      CtrlSignalTypedef *rx_signal = (CtrlSignalTypedef *)rx_buf;
      if (!ctrl_queue_enqueue(&ack_queue, rx_signal)) {
        USBSerial.println("ACK queue full! Dropping packet.");
      } else {
        USBSerial.println("ACK cached");
      }
    }
  }
  delay(100);

  // 4. 处理第二次握手包，提取单播地址并发送第三次握手
  CtrlSignalTypedef rx_signal;
  while (ctrl_queue_dequeue(&ack_queue, &rx_signal)) {
    auto rx_checksum = calc_checksum(&rx_signal);
    if (rx_checksum != rx_signal.checksum) {
      USBSerial.printf("Invalid checksum: Expected 0x%02X, Got 0x%02X\n",
                       rx_checksum, rx_signal.checksum);
      USBSerial.println();
      continue;
    }

    // 验证是否为有效第二次握手包（ACK+SYN）
    if ((rx_signal.comm_flag & COMM_FLAG_ACK) &&
        (rx_signal.comm_flag & COMM_FLAG_SYN) &&
        (rx_signal.target_id == CONTROLLER_ID ||
         rx_signal.target_id == TARGET_BROADCAST)) {

      // 提取STM32发送的单播地址
      uint8_t stm32_unicast_addr[5];
      memcpy(stm32_unicast_addr, rx_signal.unicast_addr,
             5); // 从第二次握手包获取单播地址
      USBSerial.printf("Received unicast addr from STM32: 0x");
      for (int i = 0; i < 5; i++) {
        USBSerial.printf("%02X", stm32_unicast_addr[i]);
      }
      USBSerial.println();

      // 分配设备ID并记录
      uint8_t assigned_id = next_available_id++;
      valid_ack_count++;
      USBSerial.printf("Assigning ID 0x%02X to device 0x%02X \n", assigned_id,
                       rx_signal.main_id);

      // 5. 发送第三次握手包（按提取的单播地址发送）
      CtrlSignalTypedef third_ack_signal;
      memset(&third_ack_signal, 0, sizeof(third_ack_signal));
      third_ack_signal.main_id = CONTROLLER_ID;
      third_ack_signal.target_id = rx_signal.main_id;
      third_ack_signal.control_signal = CTRL_SIGNAL_START;
      third_ack_signal.comm_flag = COMM_FLAG_ACK;
      third_ack_signal.sequence_num = rx_signal.sequence_num + 1;
      current_seq = third_ack_signal.sequence_num;
      third_ack_signal.timestamp = micros();
      third_ack_signal.alloc_id = assigned_id;
      third_ack_signal.checksum = 0;
      third_ack_signal.checksum = calc_checksum(&third_ack_signal);

      // 按STM32提供的单播地址发送第三次握手包
      send_ctrl_signal(&third_ack_signal, "ACK (Third handshake)",
                       stm32_unicast_addr);

      // 记录单播地址到DeviceInfo
      add_device(assigned_id); // 先添加设备
      int dev_idx = find_device_index(assigned_id);
      if (dev_idx != -1) {
        memcpy(connected_devices[dev_idx].unicast_addr, stm32_unicast_addr,
               5); // 保存单播地址
        USBSerial.printf("Saved unicast addr for device 0x%02X \n",
                         assigned_id);
      }

      memset(&rx_signal, 0, sizeof(rx_signal));
    } else {
      USBSerial.println("Invalid ACK packet, skipped");
    }
  }

  // 握手结束后强制重置接收模式，确保寄存器状态正确
  SI24R1_RX_Mode();
  // 清除所有可能残留的中断标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);
  // 清空接收FIFO
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_RX);
  digitalWrite(CSN_PIN, HIGH);

  // 5. 汇总结果
  USBSerial.printf("\nHandshake completed. Total %d subsensors responded.\n",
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

// 从设备缓存中获取目标序列号的数据包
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
      // USBSerial.println("\n Error seq found: %u, current seq: %u\n",
      //                  connected_devices[i].last_seq, target_seq);
      return false;
    }
  }
  return true;
}

uint8_t analyze_ack_from_sensor(uint8_t *ack_data) { return 0; }

uint8_t reset_sensors(void) {
  CtrlSignalTypedef reset_signal;
  memset(&reset_signal, 0, sizeof(reset_signal)); // 先整体清零
  reset_signal.main_id = CONTROLLER_ID;
  reset_signal.target_id = TARGET_BROADCAST;
  reset_signal.control_signal = CTRL_SIGNAL_RESET;
  reset_signal.comm_flag = COMM_FLAG_RST;
  reset_signal.sequence_num = current_seq++;
  reset_signal.timestamp = micros();
  reset_signal.alloc_id = 0;
  memset(reset_signal.reserved, 0, sizeof(reset_signal.reserved));
  reset_signal.checksum = 0; // 临时清零，发送时计算

  // 发送复位信号
  send_ctrl_signal(&reset_signal, "Reset signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     reset_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_RESET, 2000,
  //     []() { USBSerial.println("Reset ACK received"); }, false);

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   return 1; // 超时或未收到任何ACK
  // }
    uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, reset_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }
  // 打印结果
  USBSerial.printf("\nReset completed. Total %d subsensors reset.\n",
                   registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t start_recoring(void) {
  CtrlSignalTypedef start_signal;
  memset(&start_signal, 0, sizeof(start_signal)); // 先整体清零
  start_signal.main_id = CONTROLLER_ID;
  start_signal.target_id = TARGET_BROADCAST;
  start_signal.control_signal = CTRL_SIGNAL_START;
  start_signal.comm_flag = COMM_FLAG_PSH;
  start_signal.sequence_num = current_seq++;
  start_signal.timestamp = micros();
  start_signal.alloc_id = 0;
  memset(start_signal.reserved, 0, sizeof(start_signal.reserved));
  start_signal.checksum = 0; // 临时清零，发送时计算
  send_ctrl_signal(&start_signal, "Start signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     start_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_START, 1500,
  //     []() { USBSerial.println("Armed ACK received"); }, true);

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   USBSerial.printf("Failed to arm all devices. Expected %d, got %d\n",
  //                    device_count, acked_sub_sensors);
  //   return 1; // 超时或未收到足够ACK
  // }
  // 【修改】为每个已连接设备注册ACK等待，而非阻塞轮询
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, start_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_START,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }

  if (registered_count == 0) {
    USBSerial.println("No devices available for start");
    return 1;
  }

  USBSerial.printf("Registered %d devices for ACK waiting\n", registered_count);

  USBSerial.printf("\nAll %d devices armed. Sending final start command...\n",
                   registered_count);

  // 【关键新增】短暂延时确保所有设备都处理完第三次握手
  delay(10);
  send_final_command(CTRL_SIGNAL_START, "START");
  // 4. 同步序列号起点
  uint32_t min_base_seq = 0xFFFF;
  for (int i = 0; i < device_count; i++) {
    if (min_base_seq > connected_devices[i].last_seq) // 从ACK中提取从机初始序号
      min_base_seq = connected_devices[i].last_seq;
  }
  current_seq = min_base_seq + 3; // 以从机最小序号为起点

  // 打印结果
  USBSerial.printf(
      "\nStart recording completed. Total %d subsensors started.\n",
      registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t stop_recoring(void) {
  CtrlSignalTypedef stop_signal;
  memset(&stop_signal, 0, sizeof(stop_signal)); // 先整体清零
  stop_signal.main_id = CONTROLLER_ID;
  stop_signal.target_id = TARGET_BROADCAST;
  stop_signal.control_signal = CTRL_SIGNAL_STOP;
  stop_signal.comm_flag = COMM_FLAG_PSH;
  stop_signal.sequence_num = current_seq++;
  stop_signal.timestamp = micros();
  stop_signal.alloc_id = 0;
  memset(stop_signal.reserved, 0, sizeof(stop_signal.reserved));
  stop_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&stop_signal, "stop signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     stop_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_STOP, 800,
  //     []() { USBSerial.println("Stop ACK received"); }, false);

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   return 1; // 超时或未收到任何ACK
  // }
  // 【修改】为每个已连接设备注册ACK等待，而非阻塞轮询
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, stop_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_STOP,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }

  if (registered_count == 0) {
    USBSerial.println("No devices available for start");
    return 1;
  }

  USBSerial.printf("Registered %d devices for ACK waiting\n", registered_count);
  // 打印结果
  USBSerial.printf(
      "\nStop recording completed. Total %d subsensors stopped.\r\n",
      registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t pause_recording(void) {
  CtrlSignalTypedef pause_signal;
  memset(&pause_signal, 0, sizeof(pause_signal)); // 先整体清零
  pause_signal.main_id = CONTROLLER_ID;
  pause_signal.target_id = TARGET_BROADCAST;
  pause_signal.control_signal = CTRL_SIGNAL_PAUSE;
  pause_signal.comm_flag = COMM_FLAG_PSH;
  pause_signal.sequence_num = current_seq++;
  pause_signal.timestamp = micros();
  pause_signal.alloc_id = 0;
  memset(pause_signal.reserved, 0, sizeof(pause_signal.reserved));
  pause_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&pause_signal, "Pause signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     pause_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE, 800,
  //     []() { USBSerial.println("Pause ACK received"); }, false);

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   return 1; // 超时或未收到任何ACK
  // }
  // 【修改】为每个已连接设备注册ACK等待，而非阻塞轮询
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, pause_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }

  if (registered_count == 0) {
    USBSerial.println("No devices available for start");
    return 1;
  }

  USBSerial.printf("Registered %d devices for ACK waiting\n", registered_count);
  // 打印结果
  USBSerial.printf("\nPause recording completed. Total %d subsensors paused.\n",
                   registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t resume_recording(void) {
  CtrlSignalTypedef resume_signal;
  memset(&resume_signal, 0, sizeof(resume_signal)); // 先整体清零
  resume_signal.main_id = CONTROLLER_ID;
  resume_signal.target_id = TARGET_BROADCAST;
  resume_signal.control_signal = CTRL_SIGNAL_RESUME;
  resume_signal.comm_flag = COMM_FLAG_PSH;
  resume_signal.sequence_num = current_seq++;
  resume_signal.timestamp = micros();
  resume_signal.alloc_id = 0;
  memset(resume_signal.reserved, 0, sizeof(resume_signal.reserved));
  resume_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&resume_signal, "Resume signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     resume_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_RESUME, 1500,
  //     []() { USBSerial.println("Armed ACK received"); }, true);

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   USBSerial.printf("Failed to arm all devices. Expected %d, got %d\n",
  //                    device_count, acked_sub_sensors);
  //   return 1; // 超时或未收到足够ACK
  // }
  // 【修改】为每个已连接设备注册ACK等待，而非阻塞轮询
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, resume_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_RESUME,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }

  if (registered_count == 0) {
    USBSerial.println("No devices available for start");
    return 1;
  }

  USBSerial.printf("Registered %d devices for ACK waiting\n", registered_count);

  // USBSerial.printf("\nAll %d devices armed. Sending final resume
  // command...\n",
  //                  acked_sub_sensors);
  USBSerial.printf("\nAll %d devices armed. Sending final resume command...\n",
                   registered_count);

  // 【短暂延时确保所有设备都处理完第三次握手
  delay(10);
  send_final_command(CTRL_SIGNAL_RESUME, "RESUME");
  // 打印结果
  USBSerial.printf("Resume recording completed. Total %d subsensors resumed.\n",
                   registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t calibrate_icm(void) {
  CtrlSignalTypedef calibrate_signal;
  memset(&calibrate_signal, 0, sizeof(calibrate_signal)); // 先整体清零
  calibrate_signal.main_id = CONTROLLER_ID;
  calibrate_signal.target_id = TARGET_BROADCAST;
  calibrate_signal.control_signal = CTRL_SIGNAL_CALIBRATE;
  calibrate_signal.comm_flag = 0x00;
  calibrate_signal.sequence_num = current_seq++;
  calibrate_signal.timestamp = micros();
  calibrate_signal.alloc_id = 0;
  memset(calibrate_signal.reserved, 0, sizeof(calibrate_signal.reserved));
  calibrate_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&calibrate_signal, "Calibrate signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     calibrate_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_CALIBRATE,
  //     2000,
  //     []() { USBSerial.println("Calibrate ACK received"); });

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   return 1; // 超时或未收到任何ACK
  // }
  // 【修改】为每个已连接设备注册ACK等待，而非阻塞轮询
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, calibrate_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_CALIBRATE,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }

  if (registered_count == 0) {
    USBSerial.println("No devices available for start");
    return 1;
  }

  USBSerial.printf("Registered %d devices for ACK waiting\n", registered_count);
  // 打印结果
  USBSerial.printf("\nCalibrate completed. Total %d subsensors calibrated.\n",
                   registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t emergency_stop(void) {
  CtrlSignalTypedef emergency_signal;
  memset(&emergency_signal, 0, sizeof(emergency_signal)); // 先整体清零
  emergency_signal.main_id = CONTROLLER_ID;
  emergency_signal.target_id = TARGET_BROADCAST;
  emergency_signal.control_signal = CTRL_SIGNAL_EMERGENCY_STOP;
  emergency_signal.comm_flag = COMM_FLAG_RST;
  emergency_signal.sequence_num = current_seq++;
  emergency_signal.timestamp = micros();
  emergency_signal.alloc_id = 0;
  memset(emergency_signal.reserved, 0, sizeof(emergency_signal.reserved));
  emergency_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&emergency_signal, "Emergency stop signal");

  // auto acked_sub_sensors = listening_ack_from_sensor(
  //     emergency_signal.sequence_num, COMM_FLAG_ACK,
  //     CTRL_SIGNAL_EMERGENCY_STOP, 2000, []() { USBSerial.println("Emergency
  //     STOP ACK received"); });

  // if (acked_sub_sensors < device_count || device_count == 0) {
  //   return 1; // 超时或未收到任何ACK
  // }
  // 【修改】为每个已连接设备注册ACK等待，而非阻塞轮询
  uint8_t registered_count = 0;
  for (int i = 0; i < device_count; i++) {
    if (register_ack_waiter(
            i, emergency_signal.sequence_num, COMM_FLAG_ACK,
            CTRL_SIGNAL_EMERGENCY_STOP,
            1500, // 1.5秒超时
            []() { USBSerial.println("Armed ACK received"); },
            true)) { // 使用三次握手
      registered_count++;
    }
  }

  if (registered_count == 0) {
    USBSerial.println("No devices available for start");
    return 1;
  }

  USBSerial.printf("Registered %d devices for ACK waiting\n", registered_count);
  // 打印结果
  USBSerial.printf("\nEmergency stop completed. Total %d subsensors stopped.\n",
                   registered_count);
  USBSerial.println();
  return 0; // 成功
}

uint8_t send_final_command(uint8_t ctrl_signal, const char *msg) {
  // 3. 发送最终启动命令（Phase 2）
  for (int i = 0; i < device_count; i++) {
    CtrlSignalTypedef final_start;
    memset(&final_start, 0, sizeof(final_start));
    final_start.main_id = CONTROLLER_ID;
    final_start.target_id = connected_devices[i].device_id; // 单播目标
    final_start.control_signal = ctrl_signal;
    final_start.comm_flag = COMM_FLAG_PSH; // 保持PSH标志
    final_start.sequence_num = current_seq++;
    final_start.timestamp = micros();
    final_start.checksum = calc_checksum(&final_start);
    // 【关键】使用设备的单播地址发送
    send_ctrl_signal(&final_start, "Final Command",
                     connected_devices[i].unicast_addr);

    USBSerial.printf("Sent final %s to device 0x%02X via unicast\n", msg,
                     connected_devices[i].device_id);
    delay(3); // 设备间发送间隔，避免冲突
  }
  return 1;
}

// ==================== 新的非阻塞ACK等待注册 ====================

/**
 * @brief 注册一个ACK等待条件（非阻塞）
 * @param device_idx 设备索引（0-MAX_DEVICES-1）
 * @param expected_seq 期望的序列号
 * @param expected_comm_flag 期望的通信标志
 * @param expected_ctrl_signal 期望的控制信号
 * @param timeout_ms 超时时间
 * @param callback 收到ACK时的回调
 * @param use_handshake 是否处理三次握手
 * @return true 注册成功，false 该设备已有等待任务
 */
bool register_ack_waiter(uint8_t device_idx, uint8_t expected_seq,
                         uint8_t expected_comm_flag,
                         uint8_t expected_ctrl_signal, uint32_t timeout_ms,
                         void (*callback)(), bool use_handshake) {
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
  g_ack_waiters[device_idx].received = false;
  g_ack_waiters[device_idx].received_count = 0;

  xSemaphoreGive(g_ack_mutex);
  return true;
}

/**
 * @brief 取消ACK等待（通常不需要，超时自动清理）
 */
void cancel_ack_waiter(uint8_t device_idx) {
  if (device_idx >= MAX_DEVICES)
    return;
  xSemaphoreTake(g_ack_mutex, portMAX_DELAY);
  g_ack_waiters[device_idx].is_active = false;
  xSemaphoreGive(g_ack_mutex);
}

// ==================== ACK处理任务（核心分离逻辑）====================

void ack_processor_task(void *param) {
  while (1) {
    // 从全局控制队列取出接收到的包（由主循环或中断放入）
    CtrlSignalTypedef rx_signal;
    bool has_packet = false;

    // 非阻塞检查控制队列
    noInterrupts();
    has_packet = ctrl_queue_dequeue(&g_ctrl_queue, &rx_signal);
    interrupts();

    if (!has_packet) {
      delay(1); // 无数据时短暂休眠
      continue;
    }

    // 验证校验和
    if (calc_checksum(&rx_signal) != rx_signal.checksum) {
      USBSerial.println("ACK processor: Invalid checksum");
      continue;
    }

    // 检查是否是ACK包（COMM_FLAG_ACK置位）
    if (!(rx_signal.comm_flag & COMM_FLAG_ACK)) {
      // 不是ACK，可能是其他控制信号，放回队列或单独处理
      // 这里简化处理：如果是广播查询等，单独处理
      continue;
    }

    // 分发给等待者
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

        USBSerial.printf("ACK matched for device %d, seq %u\n", i,
                         rx_signal.sequence_num);

        // 如果是三次握手模式，处理第二次握手并发送第三次
        if (waiter->use_handshake && (rx_signal.comm_flag & COMM_FLAG_SYN) &&
            (rx_signal.comm_flag & COMM_FLAG_ACK)) {

          // 提取单播地址
          uint8_t stm32_unicast_addr[5];
          memcpy(stm32_unicast_addr, rx_signal.unicast_addr, 5);

          // 更新设备单播地址
          memcpy(connected_devices[i].unicast_addr, stm32_unicast_addr, 5);

          // 确定分配的ID（如果是新设备）
          uint8_t assigned_id = connected_devices[i].device_id;

          // 构建第三次握手
          CtrlSignalTypedef third_ack;
          memset(&third_ack, 0, sizeof(third_ack));
          third_ack.main_id = CONTROLLER_ID;
          third_ack.target_id = rx_signal.main_id;
          third_ack.version_type = VERSION_TYPE;
          third_ack.control_signal = waiter->expected_ctrl_signal;
          third_ack.comm_flag = COMM_FLAG_ACK;
          third_ack.sequence_num = rx_signal.sequence_num + 1;
          third_ack.timestamp = micros();
          third_ack.alloc_id = assigned_id;

          // 发送第三次握手（这会再次存入tx_queue）
          send_ctrl_signal(&third_ack, "ACK (3rd handshake)",
                           stm32_unicast_addr);

          USBSerial.printf("3rd handshake sent to device %d\n", assigned_id);
        }

        // 执行回调
        if (waiter->callback) {
          waiter->callback();
        }

        // 如果收到足够数量的ACK（对于广播），标记为完成
        // 这里简化：单设备匹配即标记完成，实际可能需要计数
        waiter->is_active = false;
        break; // 一个包只匹配一个等待者
      }
    }

    xSemaphoreGive(g_ack_mutex);

    if (!matched) {
      USBSerial.printf("Unmatched ACK from 0x%02X, seq %u\n", rx_signal.main_id,
                       rx_signal.sequence_num);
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

      USBSerial.printf("\nPreparing NAK for seq %u, target 0x%02X, retry %d\n",
                       nak_req.original_seq, nak_req.target_id,
                       nak_req.retry_count);

      // 从发送缓冲区查找原包
      uint8_t original_data[PAYLOAD_SIZE];
      uint32_t original_timestamp;
      uint8_t original_target;

      if (!tx_queue_get_by_seq(&g_tx_queue, nak_req.original_seq, original_data,
                               &original_timestamp, &original_target)) {
        USBSerial.println("\nNAK: Original packet not found in tx_queue");
        continue;
      }

      // 解析原包
      CtrlSignalTypedef *orig_pkt = (CtrlSignalTypedef *)original_data;

      // 构造NAK包（复制原包信息，修改标志）
      CtrlSignalTypedef nak_packet;
      memcpy(&nak_packet, orig_pkt, sizeof(CtrlSignalTypedef));

      // 设置NAK标志：TIMEOUT或ERROR + RESET控制信号
      nak_packet.comm_flag |= COMM_FLAG_TIMEOUT; // 或 COMM_FLAG_ERROR
      nak_packet.control_signal = CTRL_SIGNAL_RESET;
      nak_packet.timestamp = micros();
      nak_packet.sequence_num = current_seq++; // 新序列号

      // 重新计算校验和
      nak_packet.checksum = 0;
      nak_packet.checksum = calc_checksum(&nak_packet);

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

      // 发送NAK
      USBSerial.printf("Sending NAK for seq %u\n", nak_req.original_seq);
      send_ctrl_signal(&nak_packet, "NAK retransmit", send_addr);

      // 更新重试计数
      nak_req.retry_count++;
      nak_req.nak_sent_time = millis();

      // 如果重试次数未达上限，重新加入队列等待下次（简化：这里只处理一次）
      if (nak_req.retry_count < 3) {
        // 实际应该设置定时器检查是否收到对NAK的响应
        // 简化：延迟后检查，如果没有收到响应再次重试
        delay(5); // 等待响应
                  // 检查是否收到响应的逻辑...
      }
    }
  }
}

// ==================== 超时检测（可在单独任务或主循环）====================

void check_ack_timeouts() {
  uint32_t now = millis();

  xSemaphoreTake(g_ack_mutex, portMAX_DELAY);

  for (int i = 0; i < MAX_DEVICES; i++) {
    AckWaitCondition *waiter = &g_ack_waiters[i];
    if (!waiter->is_active)
      continue;

    if (now - waiter->start_time > waiter->timeout_ms) {
      // 超时
      USBSerial.printf("ACK timeout for device %d, expected seq %u\n", i,
                       waiter->expected_seq_num);

      // 标记为非活跃
      waiter->is_active = false;

      // 发送NAK请求
      NakRetransmitReq nak_req = {.original_seq = waiter->expected_seq_num,
                                  .target_id = waiter->target_device_id,
                                  .retry_count = 0,
                                  .nak_sent_time = now,
                                  .active = true};
      xQueueSend(g_nak_queue, &nak_req, 0);
    }
  }

  xSemaphoreGive(g_ack_mutex);
}

uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp,
                     uint8_t optional_alloc_id = 0x00) {
  // 发送BLE ACK
  CtrlSignalTypedef ack_signal;
  memset(&ack_signal, 0, sizeof(ack_signal)); // 先整体清零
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
  ack_signal.checksum = calc_checksum(&ack_signal); // 计算校验和

  uint8_t data[PAYLOAD_SIZE];
  memcpy(data, &ack_signal, PAYLOAD_SIZE);
  rfDataCharacteristic.setValue(data, PAYLOAD_SIZE);
  rfDataCharacteristic.notify();
  delay(10); // 给BLE一点处理时间

  return 1; // 成功
}

uint8_t analyze_ble_ctrl(uint8_t *ack_data) {
  // 检查输入数据指针有效性
  if (ack_data == nullptr) {
    USBSerial.println("Invalid ack data pointer");
    return 0xFF; // 无效指针错误
  }

  // 将接收数据转换为控制信号结构体
  CtrlSignalTypedef *ctrl_signal = (CtrlSignalTypedef *)ack_data;

  // 1. 校验和验证
  uint8_t calculated_checksum = calc_checksum(ctrl_signal);
  if (calculated_checksum != ctrl_signal->checksum) {
    USBSerial.printf("Checksum mismatch: calculated 0x%02X, received 0x%02X\n",
                     calculated_checksum, ctrl_signal->checksum);
    return 1; // 校验和错误
  }

  // 2. 目标ID验证（必须是当前控制器ID或广播地址）
  if (ctrl_signal->target_id != CONTROLLER_ID &&
      ctrl_signal->target_id != TARGET_BROADCAST) {
    USBSerial.printf("Invalid target ID: 0x%02X (expected 0x%02X or 0x%02X)\n",
                     ctrl_signal->target_id, CONTROLLER_ID, TARGET_BROADCAST);
    return 2; // 目标ID错误
  }

  // 3. 控制信号合法性验证（仅允许定义的位组合）
  const uint8_t VALID_CTRL_MASK =
      CTRL_SIGNAL_EMERGENCY_STOP | CTRL_SIGNAL_RESET | CTRL_SIGNAL_STOP |
      CTRL_SIGNAL_PAUSE | CTRL_SIGNAL_RESUME | CTRL_SIGNAL_START |
      CTRL_SIGNAL_CALIBRATE | CTRL_SIGNAL_SYNC;
  if ((ctrl_signal->control_signal & ~VALID_CTRL_MASK) != 0) {
    USBSerial.printf("Invalid control signal: 0x%02X (invalid bits set)\n",
                     ctrl_signal->control_signal);
    return 3; // 控制信号包含无效位
  }

  // 4. 通信标志合法性验证（仅允许定义的标志组合）
  const uint8_t VALID_COMM_MASK =
      COMM_FLAG_SYN | COMM_FLAG_ACK | COMM_FLAG_URG | COMM_FLAG_RST |
      COMM_FLAG_FIN | COMM_FLAG_PSH | COMM_FLAG_TIMEOUT | COMM_FLAG_ERROR;
  if ((ctrl_signal->comm_flag & ~VALID_COMM_MASK) != 0) {
    USBSerial.printf("Invalid comm flags: 0x%02X (invalid bits set)\n",
                     ctrl_signal->comm_flag);
    return 4; // 通信标志包含无效位
  }

  // 所有验证通过，开始解析（框架实现）
  uint8_t last_sequence_num =
      ctrl_signal->sequence_num + 1; // 记录上次收到的序列号

  // 解析控制信号（框架）
  if (ctrl_signal->control_signal & CTRL_SIGNAL_EMERGENCY_STOP) {
    USBSerial.println("[BLESignal] Emergency resume signal detected");
    start_sync_cd = 5000; // 启动同步CD计时器
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_EMERGENCY_STOP,
                     last_sequence_num, micros())) {
      if (emergency_stop() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_RESET) {
    USBSerial.println("[BLESignal] RESET");
    start_sync_cd = 5000; // 启动同步CD计时器
    if (send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
                     last_sequence_num, micros())) {
      // 初始化：唤醒传感器
      // 发送事件给传感器任务，避免直接调用
      xEventGroupSetBits(sensor_event_group, BOOT_SENSORS_EVENT);
      // 发送BLE确认回复
      send_ble_ack(ctrl_signal->main_id, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
                   ctrl_signal->sequence_num, micros());
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_STOP) {
    USBSerial.println("[BLESignal] STOP");
    start_sync_cd = 5000; // 启动同步CD计时器
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_STOP,
                     last_sequence_num, micros())) {
      if (stop_recoring() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_PAUSE) {
    USBSerial.println("[BLESignal] PAUSE");
    start_sync_cd = 5000; // 启动同步CD计时器
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE,
                     last_sequence_num, micros())) {
      if (pause_recording() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_RESUME) {
    USBSerial.println("[BLESignal] RESUME");
    start_sync_cd = 5000; // 启动同步CD计时器
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_RESUME,
                     last_sequence_num, micros())) {
      if (resume_recording() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_START) {
    USBSerial.println("[BLESignal] START");
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_START,
                     last_sequence_num, micros())) {
      if (start_recoring() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_CALIBRATE) {
    USBSerial.println("[BLESignal] CALIBRATE");
    start_sync_cd = 5000; // 启动同步CD计时器
    if (is_initialized &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_CALIBRATE,
                     last_sequence_num, micros())) {
      if (calibrate_icm() == 0) {
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_SYNC) {
    start_sync_cd = 5000; // 启动同步CD计时器
    USBSerial.println("[BLESignal] SYNC");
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
    USBSerial.println("Control queue full, dropping packet");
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
    USBSerial.printf("%02X ", signal[i]);
  }
  USBSerial.println(); // 加上换行便于阅读
  interrupts();
  // SmartLocker smartLocker(&shared_var_mutex, portMAX_DELAY);
  // if (smartLocker.IsLocked()) {

  // }
}

void SI24R1_Print_Status(uint8_t status) {
  USBSerial.printf("RX_DR:%s TX_DS:%s MAX_RT:%s RX_P_NO:%d TX_FULL:%s\r\n",
                   (status & RX_DR) ? "1" : "0", (status & TX_DS) ? "1" : "0",
                   (status & MAX_RT) ? "1" : "0", (status >> 1) & 0x07,
                   (status & 0x01) ? "1" : "0");
}

// FOR TEST: 打印所有寄存器
void SI24R1_Print_Registers(void) {
  USBSerial.printf("CONFIG: 0x%02X\n", SI24R1_Read_Reg(CONFIG));
  USBSerial.printf("EN_AA: 0x%02X\n", SI24R1_Read_Reg(EN_AA));
  USBSerial.printf("EN_RXADDR: 0x%02X\n", SI24R1_Read_Reg(EN_RXADDR));
  USBSerial.printf("SETUP_RETR: 0x%02X\n", SI24R1_Read_Reg(SETUP_RETR));
  USBSerial.printf("RF_CH: 0x%02X\n", SI24R1_Read_Reg(RF_CH));
  USBSerial.printf("RF_SETUP: 0x%02X\n", SI24R1_Read_Reg(RF_SETUP));
  USBSerial.printf("STATUS: 0x%02X\n", SI24R1_Read_Reg(STATUS));
  USBSerial.printf("OBSERVE_TX: 0x%02X\n", SI24R1_Read_Reg(OBSERVE_TX));
  USBSerial.printf("FIFO_STATUS: 0x%02X\n", SI24R1_Read_Reg(FIFO_STATUS));

  uint8_t addr[5];
  SI24R1_Read_Buf(R_REGISTER | RX_ADDR_P0, addr, 5);
  USBSerial.printf("RX_ADDR_P0: %02X %02X %02X %02X %02X\n", addr[0], addr[1],
                   addr[2], addr[3], addr[4]);

  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, addr, 5);
  USBSerial.printf("TX_ADDR: %02X %02X %02X %02X %02X\n", addr[0], addr[1],
                   addr[2], addr[3], addr[4]);

  USBSerial.printf("RX_PW_P0: 0x%02X\n", SI24R1_Read_Reg(RX_PW_P0));
}

// 新增传感器处理任务函数
void sensor_task(void *param) {
  while (1) {
    // 等待事件触发（永久阻塞）
    EventBits_t bits =
        xEventGroupWaitBits(sensor_event_group, BOOT_SENSORS_EVENT,
                            pdTRUE,       // 自动清除事件位
                            pdFALSE,      // 不需要等待所有位
                            portMAX_DELAY // 永久等待
        );

    // 检测到启动事件
    if (bits & BOOT_SENSORS_EVENT) {
      USBSerial.println("Sensor task: Executing boot_sensors()");
      boot_sensors(); // 在独立任务中执行耗时操作
    }
  }
}