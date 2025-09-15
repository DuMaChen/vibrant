#include "HWCDC.h"
#include "Si24R1.h"
#include "common.h"
#include "control.h"
#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

#include <assert.h>
#include <cstdint>
#include <stddef.h> // 需包含此头文件以使用offsetof
#include <string.h>
#include <vector>

static_assert(PAYLOAD_SIZE == sizeof(CtrlSignalTypedef),
              "PAYLOAD_SIZE must match CtrlSignalTypedef size!");

// 设备信息结构体
typedef struct {
  uint8_t device_id;                 // 设备ID
  uint32_t last_seq;                 // 最后接收的序列号
  bool is_connected;                 // 设备是否已连接
  uint8_t latest_data[PAYLOAD_SIZE]; // 最新数据包
} DeviceInfo;

// 全局变量
uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t packet_count = 0;
uint32_t received_count = 0;

// 新增：串口复位命令检测相关变量
char serialResetCmd[4] = {0}; // 存储接收的"RST"命令
uint8_t serialCmdIndex = 0;   // 命令字符索引

#define MAX_DEVICES 10

DeviceInfo connected_devices[MAX_DEVICES]; // 设备列表
uint8_t device_count = 0;                  // 已连接设备数量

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
    USBSerial.println("BLE client connected");
    // 连接后禁用广告，减少资源占用
    delay(200);
    pServer->getAdvertising()->stop();
  };

  void onDisconnect(BLEServer *pServer) {
    deviceConnected = false;
    USBSerial.println("BLE client disconnected");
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
  while (!USBSerial)
    ;
  USBSerial.println("ESP32-S3 Si24R1 + BLE Combined Test");

  // 初始化Si24R1
  pinMode(CE_PIN, OUTPUT);
  pinMode(CSN_PIN, OUTPUT);
  digitalWrite(CE_PIN, LOW);
  digitalWrite(CSN_PIN, HIGH);

  hspi.begin(HSPI_SCK, HSPI_MISO, HSPI_MOSI, CSN_PIN);
  hspi.setBitOrder(MSBFIRST);
  hspi.setDataMode(SPI_MODE0);
  hspi.setFrequency(1000000); // 降低到1MHz，提高稳定性

  if (SI24R1_Check()) {
    USBSerial.println("Si24R1 not detected! Check wiring.");
    while (1)
      ;
  }
  SI24R1_Config();
  SI24R1_RX_Mode();
  USBSerial.println("Si24R1 initialized.");

  // 初始化：唤醒传感器
  USBSerial.println("Awaking up Sensors...");
  if (boot_sensors() == 0) {
    USBSerial.println("Sensors awake.");
  } else {
    USBSerial.println("Failed to wake up sensors.");
    // while (1)
    //   ;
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
  USBSerial.println("BLE initialized. Waiting for BLE connections...");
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

    // 通过版本号和校验和进行初步判断
    if (ctrl_signal->version_type == VERSION_TYPE &&
        (calc_checksum(ctrl_signal) == ctrl_signal->checksum)) {
      is_control_packet = true;
    }

    if (is_control_packet) {
      USBSerial.println("Received control:");
      // 处理控制信号（如果需要）
      // 对于从机发送的控制信号（如ACK），更新设备连接状态
      // if (ctrl_signal->comm_flag & COMM_FLAG_ACK) {
      //   add_device(ctrl_signal->main_id);
      // }
    } else {
      // USBSerial.println("Received data:");
      // 解析数据包（假设IMU数据包包头包含设备ID和序列号）
      IMU45686_DataTypedef *imu_data = (IMU45686_DataTypedef *)rx_buffer;
      uint8_t device_id = imu_data->sensor_id;
      uint32_t current_seq = imu_data->pkt_seq;

      // 更新设备数据
      add_device(device_id); // 确保设备已在列表中
      update_device_data(device_id, current_seq, rx_buffer);

      USBSerial.print("Received [");
      USBSerial.print(received_count++);
      USBSerial.print("] Sensor Data: ");
      // for (int i = 0; i < PAYLOAD_SIZE; i++) {
      //   if (rx_buffer[i] < 0x10)
      //     USBSerial.print("0");
      //   USBSerial.print(rx_buffer[i], HEX);
      //   USBSerial.print(" ");
      // }
      // USBSerial.println();

      // 检查所有设备是否同步到当前序列号
      if (check_all_devices_synced(current_seq)) {
        USBSerial.printf("All devices synced at seq: %u, sending via BLE\n",
                         current_seq);

        if (deviceConnected) {
          // 蓝牙连接，依次发送所有设备的数据包
          for (int i = 0; i < device_count; i++) {
            uint8_t ble_data[PAYLOAD_SIZE];
            memcpy(&ble_data[0], connected_devices[i].latest_data,
                   PAYLOAD_SIZE);

            rfDataCharacteristic.setValue(ble_data, PAYLOAD_SIZE);
            rfDataCharacteristic.notify();
            delay(10); // 给BLE一点处理时间
          }
          USBSerial.println("\nAll synced data sent via BLE");
        } else {
          USBSerial.println("\nBLE not connected, synced data not sent");
        }
      } else {
        // 要求未同步设备重新发送数据包
        for (int i = 0; i < device_count; i++) {
          if (connected_devices[i].last_seq < current_seq) {
            // 向未同步设备发出请求包
            CtrlSignalTypedef request_signal;
            request_signal.main_id = CONTROLLER_ID;
            request_signal.target_id = connected_devices[i].device_id;
            request_signal.comm_flag = COMM_FLAG_URG;
            request_signal.control_signal = 0x00;
            request_signal.checksum = 0x00;

            send_ctrl_signal(&request_signal,
                             "Requesting unsynced device data");
          }
        }
      }
    }

    SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志

    // if (deviceConnected) {
    //   // 读取BLE特征值
    //   std::string ble_rx_data = rfDataCharacteristic.getValue();

    //   // 检查数据长度是否匹配控制信号结构
    //   if (ble_rx_data.length() == sizeof(CtrlSignalTypedef)) {
    //     USBSerial.println("\nReceived BLE control signal");
    //     // 调用解析函数处理数据
    //     uint8_t parse_result = analyze_ack((uint8_t *)ble_rx_data.c_str());
    //     if (parse_result == 0) {
    //       USBSerial.println("BLE control signal processed successfully");
    //     } else {
    //       USBSerial.printf("BLE control signal processing failed (code:
    //       %d)\n",
    //                        parse_result);
    //     }
    //   } else if (!ble_rx_data.empty()) {
    //     USBSerial.printf(
    //         "Received invalid BLE data (length: %d, expected: %d)\n",
    //         ble_rx_data.length(), sizeof(CtrlSignalTypedef));
    //   }
    // }

    // if (deviceConnected) {
    //   rfDataCharacteristic.setValue(rx_buffer, PAYLOAD_SIZE);
    //   rfDataCharacteristic.notify();
    //   USBSerial.println("Data sent via BLE");
    // } else {
    //   USBSerial.println("BLE not connected, data not sent");
    // }

    // SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志
  }

  // 定期发送测试射频数据包
  if (millis() - last_tx_time > 2000) {
    // uint8_t tx_data[PAYLOAD_SIZE];
    // tx_data[0] = CONTROLLER_ID; // 控制器ID，表明包为主控发出
    // for (int i = 1; i < PAYLOAD_SIZE; i++) {
    //   tx_data[i] = (packet_count + i) & 0xFF;
    // }

    // SI24R1_TX_Mode();
    // SI24R1_TxPacket(tx_data);

    // // 等待发送完成
    // uint32_t tx_start = millis();
    // while (1) {
    //   uint8_t tx_status = SI24R1_Read_Reg(STATUS);
    //   if (tx_status & (TX_DS | MAX_RT)) {
    //     SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
    //     break;
    //   }
    //   if (millis() - tx_start > 500) {
    //     USBSerial.println("TX timeout!");
    //     break;
    //   }
    //   delayMicroseconds(100);
    // }

    // SI24R1_RX_Mode();
    // USBSerial.print("Sent packet [");
    // USBSerial.print(packet_count++);
    // USBSerial.println("]");
    // last_tx_time = millis();
  }

  // 短延时平衡CPU负载和响应速度
  delay(10);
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

uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal,
                         const char *extra_info) {
  // 计算校验和
  ctrl_signal->version_type = VERSION_TYPE;
  uint8_t checksum = calc_checksum(ctrl_signal);
  ctrl_signal->checksum = checksum;

  uint8_t tx_data[PAYLOAD_SIZE] = {0}; // 初始化数组，避免残留数据
  auto p = (uint8_t *)ctrl_signal;
  for (int i = 0; i < sizeof(CtrlSignalTypedef); i++) { // 仅复制有效结构大小
    tx_data[i] = p[i];
  }
  // USBSerial.print("Send [");
  // USBSerial.print(received_count++);
  // USBSerial.print("]: ");
  // for (int i = 0; i < PAYLOAD_SIZE; i++) {
  //   if (tx_data[i] < 0x10)
  //     USBSerial.print("0");
  //   USBSerial.print(tx_data[i], HEX);
  //   USBSerial.print(" ");
  // }
  // USBSerial.println();

  SI24R1_TX_Mode();
  SI24R1_TxPacket(tx_data);

  // 等待发送完成
  uint32_t tx_start = millis();
  uint8_t tx_status = 0;
  while (1) {
    tx_status = SI24R1_Read_Reg(STATUS);
    if (tx_status & (TX_DS | MAX_RT)) {
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT); // 清除标志
      break;
    }
    if (millis() - tx_start > 500) {
      USBSerial.print("TX Timeout! ");
      break;
    }
    delayMicroseconds(100);
  }

  // 强制清空发送FIFO，避免残留数据干扰下次发送
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);

  SI24R1_RX_Mode(); // 确保切回接收模式

  if ((tx_status & TX_DS) || (tx_status & MAX_RT)) {
    USBSerial.printf("Sent packet [%d]: %s\n", packet_count++, extra_info);
    USBSerial.println();
    return 0;
  } else {
    USBSerial.printf("Send failed [%d]: %s\n", packet_count++, extra_info);
    USBSerial.println();
    return 1;
  }
}

// 添加新设备
void add_device(uint8_t device_id) {
  if (device_count < MAX_DEVICES && find_device_index(device_id) == -1) {
    connected_devices[device_count].device_id = device_id;
    connected_devices[device_count].last_seq = 0;
    connected_devices[device_count].is_connected = true;
    device_count++;
    USBSerial.printf("Added new device: 0x%02X, total: %d\n", device_id,
                     device_count);
  }
}

uint8_t boot_sensors() {
  // 向传感器群发送SYN启动信号
  // 1. 发送第一次握手：SYN包
  // 在初始化syn_signal时补充显式初始化
  CtrlSignalTypedef syn_signal;
  memset(&syn_signal, 0, sizeof(syn_signal)); // 先整体清零
  syn_signal.main_id = CONTROLLER_ID;
  syn_signal.target_id = TARGET_BROADCAST;
  syn_signal.control_signal = CTRL_SIGNAL_START;
  syn_signal.comm_flag = COMM_FLAG_SYN;
  syn_signal.sequence_num = packet_count++;
  syn_signal.timestamp = micros();
  syn_signal.alloc_id = 0;
  // reserved已通过memset清零，无需重复设置
  syn_signal.checksum = 0; // 临时清零，发送时计算

  // 发送SYN包
  send_ctrl_signal(&syn_signal, "SYN (First handshake)");
  const uint32_t syn_seq = syn_signal.sequence_num; // 记录SYN序列号

  // 2. 初始化ACK收集变量
  const uint32_t HANDSHAKE_TIMEOUT = 2000; // 2秒超时时间
  const uint32_t start_time = millis();
  uint8_t next_available_id = 1; // 从1开始分配ID（0为广播/未分配）
  uint8_t *acked_sub_sensors = new uint8_t[256](); // 堆分配

  if (acked_sub_sensors == nullptr) {
    USBSerial.println("Memory allocation failed!");
    return 1;
  } // 记录已确认的从机ID
  uint8_t valid_ack_count = 0; // 有效从机计数

  // 3. 等待从机ACK并发送ACK（三次握手）
  while (millis() - start_time < HANDSHAKE_TIMEOUT) {
    // 检查射频接收状态
    volatile uint8_t status = SI24R1_Read_Reg(STATUS);
    if (status & RX_DR) { // 有接收数据
      uint8_t rx_buf[PAYLOAD_SIZE];
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buf, PAYLOAD_SIZE);
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志

      // 解析接收数据为控制信号结构
      CtrlSignalTypedef *rx_signal = (CtrlSignalTypedef *)rx_buf;

      // 校验和验证
      auto rx_checksum = calc_checksum(rx_signal);
      USBSerial.print("Received ACK:");
      for (int i = 0; i < PAYLOAD_SIZE; i++) {
        if (rx_buf[i] < 0x10)
          USBSerial.print("0");
        USBSerial.print(rx_buf[i], HEX);
        USBSerial.print(" ");
      }
      USBSerial.println();
      if (rx_checksum != rx_signal->checksum) {
        USBSerial.print("Invalid checksum: Expected");
        USBSerial.print(rx_checksum, HEX);
        USBSerial.print(", Got");
        USBSerial.println(rx_signal->checksum, HEX);
        continue;
      }

      // 验证是否为有效ACK+SYN包（对应本次SYN）
      if ((rx_signal->comm_flag & COMM_FLAG_ACK) && // ACK标志
          (rx_signal->comm_flag & COMM_FLAG_SYN) && // SYN标志
          //(rx_signal->sequence_num == syn_seq + 1) && // 序列号验证（TCP逻辑）
          (rx_signal->target_id == CONTROLLER_ID ||
           rx_signal->target_id == TARGET_BROADCAST)) { // 目标正确

        // 新从机首次响应
        if (!acked_sub_sensors[rx_signal->main_id]) {
          // 分配新ID
          uint8_t assigned_id = next_available_id++;
          acked_sub_sensors[rx_signal->main_id] =
              assigned_id; // 记录原始ID与分配ID的映射

          valid_ack_count++;
          USBSerial.printf(
              "Assigning ID 0x%02X to new device (original ID: 0x%02X)\n",
              assigned_id, rx_signal->main_id);
          USBSerial.println();

          delayMicroseconds(100); // 延迟100us

          // 4. 发送第三次握手：ACK包
          CtrlSignalTypedef syn_ack_signal;
          syn_ack_signal.main_id = CONTROLLER_ID;
          syn_ack_signal.target_id = rx_signal->main_id; // 单播回应
          syn_ack_signal.control_signal = CTRL_SIGNAL_START;
          syn_ack_signal.comm_flag = COMM_FLAG_ACK;                  // ACK标志
          syn_ack_signal.sequence_num = rx_signal->sequence_num + 1; // 新序列号
          syn_ack_signal.timestamp = micros();
          syn_ack_signal.alloc_id = assigned_id; // 设置分配的ID
          memset(syn_ack_signal.reserved, 0, sizeof(syn_ack_signal.reserved));
          syn_ack_signal.checksum = 0;

          send_ctrl_signal(&syn_ack_signal, "ACK (Third handshake)");
          USBSerial.printf("Sent ACK with allocated ID to sub sensors 0x%02X\n",
                           rx_signal->main_id);
          USBSerial.println();
          add_device(assigned_id); // 加入设备到连接到设备向量
        }
      }
    }
    delay(10); // 降低CPU占用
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
  delete[] acked_sub_sensors;         // 释放堆内存
  return valid_ack_count > 0 ? 0 : 1; // 0表示至少有一个从机响应，1表示无响应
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
void update_device_data(uint8_t device_id, uint32_t seq, uint8_t *data) {
  int index = find_device_index(device_id);
  if (index != -1) {
    connected_devices[index].last_seq = seq;
    memcpy(connected_devices[index].latest_data, data, PAYLOAD_SIZE);
  }
}

// 检查所有设备是否都有相同的序列号
bool check_all_devices_synced(uint32_t target_seq) {
  if (device_count == 0)
    return false;

  for (int i = 0; i < device_count; i++) {
    if (!connected_devices[i].is_connected ||
        connected_devices[i].last_seq != target_seq) {
      return false;
    }
  }
  return true;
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
  USBSerial.println("Valid control signal received, starting analysis...");
  uint8_t last_sequence_num = ctrl_signal->sequence_num; // 记录上次收到的序列号

  // // 解析通信标志（框架）

  // 解析控制信号（框架）
  if (ctrl_signal->control_signal & CTRL_SIGNAL_EMERGENCY_STOP) {
    USBSerial.println("[FRAMEWORK] Emergency stop signal detected");
    // TODO: 实现紧急停止逻辑
    return 0; // 成功
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_RESET) {
    USBSerial.println("[FRAMEWORK] Reset signal detected");
    if (reset_sensors() == 0) {
      // 向蓝牙发送复位完成ACK
      if (send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
                       last_sequence_num, micros())) {
        USBSerial.println("Reset completed.");
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_STOP) {
    USBSerial.println("[FRAMEWORK] Stop signal detected");
    if (stop_recoring() == 0) {
      if (send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_STOP,
                       last_sequence_num, micros())) {
        USBSerial.println("Stop recording completed.");
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_PAUSE) {
    USBSerial.println("[FRAMEWORK] Pause signal detected");
    if (start_recoring() == 0 &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE,
                     last_sequence_num, micros())) {
      USBSerial.println("Pause completed.");
      return 0; // 成功
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_RESUME) {
    USBSerial.println("[FRAMEWORK] Resume signal detected");
    if (start_recoring() == 0 &&
        send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_RESUME,
                     last_sequence_num, micros())) {
      USBSerial.println("Resume completed.");
      return 0; // 成功
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_START) {
    USBSerial.println("[FRAMEWORK] Start signal detected");
    if (start_recoring() == 0) {
      if (send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_START,
                       last_sequence_num, micros())) {
        USBSerial.println("Start recording completed.");
        return 0; // 成功
      }
    }
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_CALIBRATE) {
    USBSerial.println("[FRAMEWORK] Calibrate signal detected");
    // TODO: 实现校准逻辑
  } else if (ctrl_signal->control_signal & CTRL_SIGNAL_SYNC) {
    USBSerial.println("[FRAMEWORK] Sync signal detected");
    // TODO: 实现同步逻辑
  }

  return 0; // 解析成功
}

uint8_t analyze_ack_from_sensor(uint8_t *ack_data) { return 0; }

uint8_t reset_sensors(void) {
  CtrlSignalTypedef reset_signal;
  memset(&reset_signal, 0, sizeof(reset_signal)); // 先整体清零
  reset_signal.main_id = CONTROLLER_ID;
  reset_signal.target_id = TARGET_BROADCAST;
  reset_signal.control_signal = CTRL_SIGNAL_RESET;
  reset_signal.comm_flag = COMM_FLAG_RST;
  reset_signal.sequence_num = packet_count++;
  reset_signal.timestamp = micros();
  reset_signal.alloc_id = 0;
  memset(reset_signal.reserved, 0, sizeof(reset_signal.reserved));
  reset_signal.checksum = 0; // 临时清零，发送时计算

  // 发送复位信号
  send_ctrl_signal(&reset_signal, "Reset signal");

  auto acked_sub_sensors = listening_ack_from_sensor(
      reset_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_RESET, 2000,
      []() { USBSerial.println("Reset ACK received"); });

  if (acked_sub_sensors < device_count || device_count == 0) {
    USBSerial.printf("\nNo ACK received from any sub sensor.\n");
    return 1; // 超时或未收到任何ACK
  }
  // 打印结果
  USBSerial.printf("\nReset completed. Total %d subsensors reset.\n",
                   acked_sub_sensors);
  return 0; // 成功
}

uint8_t start_recoring(void) {
  CtrlSignalTypedef start_signal;
  memset(&start_signal, 0, sizeof(start_signal)); // 先整体清零
  start_signal.main_id = CONTROLLER_ID;
  start_signal.target_id = TARGET_BROADCAST;
  start_signal.control_signal = CTRL_SIGNAL_START;
  start_signal.comm_flag = COMM_FLAG_PSH;
  start_signal.sequence_num = packet_count++;
  start_signal.timestamp = micros();
  start_signal.alloc_id = 0;
  memset(start_signal.reserved, 0, sizeof(start_signal.reserved));
  start_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&start_signal, "Start signal");

  auto acked_sub_sensors = listening_ack_from_sensor(
      start_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_START, 2000,
      []() { USBSerial.println("Start ACK received"); });

  if (acked_sub_sensors < device_count || device_count == 0) {
    USBSerial.printf("\nNo ACK received from any sub sensor.\n");
    return 1; // 超时或未收到任何ACK
  }
  // 打印结果
  USBSerial.printf(
      "\nStart recording completed. Total %d subsensors started.\n",
      acked_sub_sensors);
  return 0; // 成功
}

uint8_t stop_recoring(void) {
  CtrlSignalTypedef stop_signal;
  memset(&stop_signal, 0, sizeof(stop_signal)); // 先整体清零
  stop_signal.main_id = CONTROLLER_ID;
  stop_signal.target_id = TARGET_BROADCAST;
  stop_signal.control_signal = CTRL_SIGNAL_STOP;
  stop_signal.comm_flag = COMM_FLAG_PSH;
  stop_signal.sequence_num = packet_count++;
  stop_signal.timestamp = micros();
  stop_signal.alloc_id = 0;
  memset(stop_signal.reserved, 0, sizeof(stop_signal.reserved));
  stop_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&stop_signal, "Stop signal");

  auto acked_sub_sensors = listening_ack_from_sensor(
      stop_signal.sequence_num, COMM_FLAG_ACK, CTRL_SIGNAL_STOP, 2000,
      []() { USBSerial.println("Stop ACK received"); });

  if (acked_sub_sensors < device_count || device_count == 0) {
    USBSerial.printf("\nNo ACK received from any sub sensor.\n");
    return 1; // 超时或未收到任何ACK
  }
  // 打印结果
  USBSerial.printf("\nStop recording completed. Total %d subsensors stopped.\n",
                   acked_sub_sensors);
  return 0; // 成功
}

uint8_t pause_recording() {
  CtrlSignalTypedef pause_signal;
  memset(&pause_signal, 0, sizeof(pause_signal)); // 先整体清零
  pause_signal.main_id = CONTROLLER_ID;
  pause_signal.target_id = TARGET_BROADCAST;
  pause_signal.control_signal = CTRL_SIGNAL_PAUSE;
  pause_signal.comm_flag = COMM_FLAG_PSH;
  pause_signal.sequence_num = packet_count++;
  pause_signal.timestamp = micros();
  pause_signal.alloc_id = 0;
  memset(pause_signal.reserved, 0, sizeof(pause_signal.reserved));
  pause_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&pause_signal, "Pause signal");

  auto acked_sub_sensors = listening_ack_from_sensor(
      pause_signal.sequence_num, COMM_FLAG_PSH, CTRL_SIGNAL_PAUSE, 2000,
      []() { USBSerial.println("Pause ACK received"); });

  if (acked_sub_sensors < device_count || device_count == 0) {
    USBSerial.printf("\nNo ACK received from any sub sensor.\n");
    return 1; // 超时或未收到任何ACK
  }
  // 打印结果
  USBSerial.printf("\nPause recording completed. Total %d subsensors paused.\n",
                   acked_sub_sensors);
  return 0; // 成功
}

uint8_t resume_recording() {
  CtrlSignalTypedef resume_signal;
  memset(&resume_signal, 0, sizeof(resume_signal)); // 先整体清零
  resume_signal.main_id = CONTROLLER_ID;
  resume_signal.target_id = TARGET_BROADCAST;
  resume_signal.control_signal = CTRL_SIGNAL_RESUME;
  resume_signal.comm_flag = COMM_FLAG_PSH;
  resume_signal.sequence_num = packet_count++;
  resume_signal.timestamp = micros();
  resume_signal.alloc_id = 0;
  memset(resume_signal.reserved, 0, sizeof(resume_signal.reserved));
  resume_signal.checksum = 0; // 临时清零，发送时计算

  send_ctrl_signal(&resume_signal, "Resume signal");

  auto acked_sub_sensors = listening_ack_from_sensor(
      resume_signal.sequence_num, COMM_FLAG_PSH, CTRL_SIGNAL_RESUME, 2000,
      []() { USBSerial.println("Resume ACK received"); });

  if (acked_sub_sensors < device_count || device_count == 0) {
    USBSerial.printf("\nNo ACK received from any sub sensor.\n");
    return 1; // 超时或未收到任何ACK
  }
  // 打印结果
  USBSerial.printf(
      "\nResume recording completed. Total %d subsensors resumed.\n",
      acked_sub_sensors);
  return 0; // 成功
}

uint8_t listening_ack_from_sensor(uint8_t expected_seq_num,
                                  uint8_t expected_comm_flag,
                                  uint8_t expected_ctrl_signal,
                                  uint32_t timeout_ms, void (*callback)()) {
  // 等待从机ACK并发送ACK
  const uint32_t HANDSHAKE_TIMEOUT = 2000; // 2秒超时时间
  const uint32_t start_time = millis();
  uint8_t acked_sub_sensors = 0; // 已确认的从机计数

  // 等待从机ACK并发送ACK（复位）
  while (millis() - start_time < HANDSHAKE_TIMEOUT) {
    // 检查射频接收状态
    volatile uint8_t status = SI24R1_Read_Reg(STATUS);
    if (status & RX_DR) { // 有接收数据
      uint8_t rx_buf[PAYLOAD_SIZE];
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buf, PAYLOAD_SIZE);
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志

      // 解析接收数据为控制信号结构
      CtrlSignalTypedef *rx_signal = (CtrlSignalTypedef *)rx_buf;

      // 校验和验证
      auto rx_checksum = calc_checksum(rx_signal);
      if (rx_checksum != rx_signal->checksum) {
        USBSerial.print("Invalid checksum: Expected");
        USBSerial.print(rx_checksum, HEX);
        USBSerial.print(", Got");
        USBSerial.println(rx_signal->checksum, HEX);
        continue;
      }
      USBSerial.print("Received ACK:");
      for (int i = 0; i < PAYLOAD_SIZE; i++) {
        if (rx_buf[i] < 0x10)
          USBSerial.print("0");
        USBSerial.print(rx_buf[i], HEX);
        USBSerial.print(" ");
      }
      USBSerial.println();
      // 验证给定的位是否符合预期
      if ((expected_comm_flag == 0x00 ||
           (rx_signal->comm_flag & expected_comm_flag) == expected_comm_flag) &&
          (expected_ctrl_signal == 0x00 ||
           (rx_signal->control_signal & expected_ctrl_signal) ==
               expected_ctrl_signal)) {
        acked_sub_sensors++;
        USBSerial.printf("Received ACK from sub sensor 0x%02X\n",
                         rx_signal->main_id);
        callback(); // 执行回调函数
        continue;

      } else {
        USBSerial.printf("Invalid ACK packet from sub sensor 0x%02X\n",
                         rx_signal->main_id);
      }
    }
    delay(10); // 降低CPU占用
  }
  // 复位结束后强制重置接收模式，确保寄存器状态正确
  SI24R1_RX_Mode();
  // 清除所有可能残留的中断标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);
  // 清空接收FIFO
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_RX);
  digitalWrite(CSN_PIN, HIGH);

  if (acked_sub_sensors < device_count || device_count == 0) {
    USBSerial.printf("\nNo ACK received from any sub sensor.\n");
    return 0x00; // 超时或未收到任何ACK
  }

  return acked_sub_sensors; // 成功
}

uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp) {
  // 发送BLE ACK
  CtrlSignalTypedef ack_signal;
  memset(&ack_signal, 0, sizeof(ack_signal)); // 先整体清零
  ack_signal.main_id = CONTROLLER_ID;
  ack_signal.target_id = target_id;
  ack_signal.control_signal = ctrl_signal;
  ack_signal.comm_flag = comm_flag;
  ack_signal.sequence_num = sequence_num;
  ack_signal.timestamp = timestamp;
  ack_signal.alloc_id = 0;
  memset(ack_signal.reserved, 0, sizeof(ack_signal.reserved));
  ack_signal.checksum = 0;                          // 临时清零，发送时计算
  ack_signal.checksum = calc_checksum(&ack_signal); // 计算校验和

  uint8_t data[PAYLOAD_SIZE];
  memcpy(data, &ack_signal, PAYLOAD_SIZE);
  rfDataCharacteristic.setValue(data, PAYLOAD_SIZE + 1);
  rfDataCharacteristic.notify();
  delay(10); // 给BLE一点处理时间

  return 0; // 成功
}