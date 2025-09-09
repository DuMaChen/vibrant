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
#include <string.h>

static_assert(PAYLOAD_SIZE == sizeof(CtrlSignalTypedef),
              "PAYLOAD_SIZE must match CtrlSignalTypedef size!");

// 全局变量
uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t packet_count = 0;
uint32_t received_count = 0;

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
    Serial.println("BLE client connected");
    // 连接后禁用广告，减少资源占用
    delay(200);
    pServer->getAdvertising()->stop();
  };

  void onDisconnect(BLEServer *pServer) {
    deviceConnected = false;
    Serial.println("BLE client disconnected");
    // 断开后重新开始广告
    delay(200);
    pServer->getAdvertising()->start();
  }
};

// 打印Si24R1寄存器信息（调试用）
void printAllRegisters() {
  Serial.println("\n===== Si24R1 Registers =====");
  Serial.printf("CONFIG: 0x%02X\n", SI24R1_Read_Reg(CONFIG));
  Serial.printf("EN_AA: 0x%02X\n", SI24R1_Read_Reg(EN_AA));
  Serial.printf("EN_RXADDR: 0x%02X\n", SI24R1_Read_Reg(EN_RXADDR));
  Serial.printf("STATUS: 0x%02X\n", SI24R1_Read_Reg(STATUS));
  Serial.println("===========================\n");
}

void setup() {
  Serial.begin(115200);
  while (!Serial)
    ;
  Serial.println("ESP32-S3 Si24R1 + BLE Combined Test");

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
    Serial.println("Si24R1 not detected! Check wiring.");
    while (1)
      ;
  }
  SI24R1_Config();
  SI24R1_RX_Mode();
  Serial.println("Si24R1 initialized.");

  // 初始化：唤醒传感器
  Serial.println("Awaking up Sensors...");
  if (boot_sensors() == 0) {
    Serial.println("Sensors awake.");
  } else {
    Serial.println("Failed to wake up sensors.");
    // while (1)
    //   ;
  }
  // delay(1000);

  // 初始化BLE
  BLEDevice::init(bleServerName);
  BLEServer *pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  // 创建服务和特征
  BLEService *pService = pServer->createService(SERVICE_UUID);
  pService->addCharacteristic(&rfDataCharacteristic);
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
  Serial.println("BLE initialized. Waiting for BLE connections...");
}

void loop() {
  // 处理Si24R1接收
  uint8_t status = SI24R1_Read_Reg(STATUS);
  if (status & RX_DR) {
    SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
    Serial.print("Received [");
    Serial.print(received_count++);
    Serial.print("]: ");
    for (int i = 0; i < PAYLOAD_SIZE; i++) {
      if (rx_buffer[i] < 0x10)
        Serial.print("0");
      Serial.print(rx_buffer[i], HEX);
      Serial.print(" ");
    }
    Serial.println();

    if (deviceConnected) {
      rfDataCharacteristic.setValue(rx_buffer, PAYLOAD_SIZE);
      rfDataCharacteristic.notify();
      Serial.println("Data sent via BLE");
    } else {
      Serial.println("BLE not connected, data not sent");
    }

    SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志
  }

  // 定期发送测试射频数据包
  if (millis() - last_tx_time > 2000) {
    uint8_t tx_data[PAYLOAD_SIZE];
    tx_data[0] = CONTROLLER_ID; // 控制器ID，表明包为主控发出
    for (int i = 1; i < PAYLOAD_SIZE; i++) {
      tx_data[i] = (packet_count + i) & 0xFF;
    }

    SI24R1_TX_Mode();
    SI24R1_TxPacket(tx_data);

    // 等待发送完成
    uint32_t tx_start = millis();
    while (1) {
      uint8_t tx_status = SI24R1_Read_Reg(STATUS);
      if (tx_status & (TX_DS | MAX_RT)) {
        SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
        break;
      }
      if (millis() - tx_start > 500) {
        Serial.println("TX timeout!");
        break;
      }
      delayMicroseconds(100);
    }

    SI24R1_RX_Mode();
    Serial.print("Sent packet [");
    Serial.print(packet_count++);
    Serial.println("]");
    last_tx_time = millis();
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
      Serial.print("Si24R1 check failed at byte ");
      Serial.println(i);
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

// 打印状态寄存器信息
void printStatus(uint8_t status) {
  Serial.print("RX_DR:");
  Serial.print((status & RX_DR) ? "1" : "0");
  Serial.print(" TX_DS:");
  Serial.print((status & TX_DS) ? "1" : "0");
  Serial.print(" MAX_RT:");
  Serial.print((status & MAX_RT) ? "1" : "0");
  Serial.print(" RX_P_NO:");
  Serial.print((status >> 1) & 0x07);
  Serial.print(" TX_FULL:");
  Serial.println((status & 0x01) ? "1" : "0");
}

// 校验和计算函数
uint8_t calc_checksum(const uint8_t *data, uint16_t len) {
  uint16_t sum = 0;
  for (uint16_t i = 0; i < len; i++) {
    sum += data[i];
  }
  return (uint8_t)(sum & 0xFF);
}

uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal,
                         const char *extra_info) {
  // 计算校验和
  uint8_t checksum =
      calc_checksum((uint8_t *)ctrl_signal, sizeof(CtrlSignalTypedef) - 1);
  ctrl_signal->checksum = checksum;

  uint8_t tx_data[PAYLOAD_SIZE] = {0}; // 初始化数组，避免残留数据
  auto p = (uint8_t *)ctrl_signal;
  for (int i = 0; i < sizeof(CtrlSignalTypedef); i++) { // 仅复制有效结构大小
    tx_data[i] = p[i];
  }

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
      Serial.print("TX Timeout! ");
      break;
    }
    delayMicroseconds(100);
  }

  // 强制清空发送FIFO，避免残留数据干扰下次发送
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_TX);
  digitalWrite(CSN_PIN, HIGH);

  SI24R1_RX_Mode(); // 确保切回接收模式

  if (tx_status & TX_DS) {
    Serial.printf("Sent packet [%d]: %s\n", packet_count++, extra_info);
    return 0;
  } else {
    Serial.printf("Send failed [%d]: %s\n", packet_count++, extra_info);
    return 1;
  }
}

uint8_t boot_sensors() {
  // 向传感器群发送SYN启动信号
  // 1. 发送第一次握手：SYN包
  CtrlSignalTypedef syn_signal;
  syn_signal.main_id = CONTROLLER_ID;
  syn_signal.target_id = TARGET_BROADCAST; // 广播到所有从机
  syn_signal.control_signal = CTRL_SIGNAL_START;
  syn_signal.comm_flag = COMM_FLAG_SYN;     // 标记为SYN包
  syn_signal.sequence_num = packet_count++; // 初始序列号（递增）
  syn_signal.timestamp = micros();          // 微秒级时间戳
  memset(syn_signal.reserved, 0, sizeof(syn_signal.reserved));
  syn_signal.checksum = 0; // 先清零，发送时计算

  // 发送SYN包
  send_ctrl_signal(&syn_signal, "SYN (First handshake)");
  const uint32_t syn_seq = syn_signal.sequence_num; // 记录SYN序列号

  // 2. 初始化ACK收集变量
  const uint32_t HANDSHAKE_TIMEOUT = 2000; // 2秒超时时间
  const uint32_t start_time = millis();
  uint8_t *acked_sub_sensors = new uint8_t[256](); // 堆分配
  if (acked_sub_sensors == nullptr) {
    Serial.println("Memory allocation failed!");
    return 1;
  } // 记录已确认的从机ID
  uint8_t valid_ack_count = 0; // 有效从机计数

  // 3. 等待从机ACK并发送ACK（三次握手）
  while (millis() - start_time < HANDSHAKE_TIMEOUT) {
    // 检查射频接收状态
    const uint8_t status = SI24R1_Read_Reg(STATUS);
    if (status & RX_DR) { // 有接收数据
      uint8_t rx_buf[PAYLOAD_SIZE];
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buf, PAYLOAD_SIZE);
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志

      // 解析接收数据为控制信号结构
      CtrlSignalTypedef *rx_signal = (CtrlSignalTypedef *)rx_buf;

      // 校验和验证
      if (calc_checksum((uint8_t *)rx_signal, sizeof(CtrlSignalTypedef) - 1) !=
          rx_signal->checksum) {
        Serial.println("Invalid checksum, skip packet");
        continue;
      }

      // 验证是否为有效ACK+SYN包（对应本次SYN）
      if ((rx_signal->comm_flag & COMM_FLAG_ACK) &&   // ACK标志
          (rx_signal->comm_flag & COMM_FLAG_SYN) &&   // SYN标志
          (rx_signal->sequence_num == syn_seq + 1) && // 序列号验证（TCP逻辑）
          (rx_signal->target_id == CONTROLLER_ID ||
           rx_signal->target_id == TARGET_BROADCAST)) { // 目标正确

        // 新从机首次响应
        if (!acked_sub_sensors[rx_signal->main_id]) {
          acked_sub_sensors[rx_signal->main_id] = 1;
          valid_ack_count++;
          Serial.printf("Received ACK from sub sensors 0x%02X (total: %d)\n",
                        rx_signal->main_id, valid_ack_count);

          // 4. 发送第三次握手：SYN+ACK包
          CtrlSignalTypedef syn_ack_signal;
          syn_ack_signal.main_id = CONTROLLER_ID;
          syn_ack_signal.target_id = rx_signal->main_id; // 单播回应
          syn_ack_signal.control_signal = CTRL_SIGNAL_START;
          syn_ack_signal.comm_flag =
              COMM_FLAG_SYN | COMM_FLAG_ACK;            // SYN+ACK标志
          syn_ack_signal.sequence_num = packet_count++; // 新序列号
          syn_ack_signal.timestamp = micros();
          memset(syn_ack_signal.reserved, 0, sizeof(syn_ack_signal.reserved));
          syn_ack_signal.checksum = 0;

          send_ctrl_signal(&syn_ack_signal, "ACK (Third handshake)");
          Serial.printf("Sent ACK to sub sensors 0x%02X\n", rx_signal->main_id);
        }
      }
    }
    delay(10); // 降低CPU占用
  }
  // 关键修复：握手结束后强制重置接收模式，确保寄存器状态正确
  SI24R1_RX_Mode();
  // 清除所有可能残留的中断标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);
  // 清空接收FIFO
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(FLUSH_RX);
  digitalWrite(CSN_PIN, HIGH);

  // 5. 汇总结果
  Serial.printf("\nHandshake completed. Total %d subsensors responded.\n",
                valid_ack_count);
  delete[] acked_sub_sensors;         // 释放堆内存
  return valid_ack_count > 0 ? 0 : 1; // 0表示至少有一个从机响应，1表示无响应
}
