#include "Si24R1.h"
#include "control.h"
#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

// 全局变量
uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t packet_count = 0;
uint32_t received_count = 0;

// BLE 配置
#define bleServerName "ESP32-S3-RF-BLE"
#define SERVICE_UUID "91bad492-b950-4226-aa2b-4ede9fa42f59"
#define RF_DATA_CHARACTERISTIC_UUID "cba1d466-344c-4be3-ab3f-189f80dd7518"

#define CONTROLLER_ID 0xFE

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

// 打印Si24R1寄存器信息（调试用）
void printAllRegisters() {
  USBSerial.println("\n===== Si24R1 Registers =====");
  USBSerial.printf("CONFIG: 0x%02X\n", SI24R1_Read_Reg(CONFIG));
  USBSerial.printf("EN_AA: 0x%02X\n", SI24R1_Read_Reg(EN_AA));
  USBSerial.printf("EN_RXADDR: 0x%02X\n", SI24R1_Read_Reg(EN_RXADDR));
  USBSerial.printf("STATUS: 0x%02X\n", SI24R1_Read_Reg(STATUS));
  USBSerial.println("===========================\n");
}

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
  hspi.setFrequency(10000000);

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
  if(boot_sensors() == 0) {
    USBSerial.println("Sensors awake.");
  } else {
    USBSerial.println("Failed to wake up sensors.");
    while (1)
      ;
  }
  delay(1000);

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
  USBSerial.println("BLE initialized. Waiting for BLE connections...");



}

void loop() {
  // 处理Si24R1接收
  uint8_t status = SI24R1_Read_Reg(STATUS);
  if (status & RX_DR) {
    SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
    USBSerial.print("Received [");
    USBSerial.print(received_count++);
    USBSerial.print("]: ");
    for (int i = 0; i < PAYLOAD_SIZE; i++) {
      if (rx_buffer[i] < 0x10)
        USBSerial.print("0");
      USBSerial.print(rx_buffer[i], HEX);
      USBSerial.print(" ");
    }
    USBSerial.println();

    if (deviceConnected) {
      rfDataCharacteristic.setValue(rx_buffer, PAYLOAD_SIZE);
      rfDataCharacteristic.notify();
      USBSerial.println("Data sent via BLE");
    } else {
      USBSerial.println("BLE not connected, data not sent");
    }

    SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR); // 清除接收标志
  }

  // //定期发送测试射频数据包
  // if (millis() - last_tx_time > 2000) {
  //   uint8_t tx_data[PAYLOAD_SIZE];
  //   tx_data[0] = CONTROLLER_ID; // 控制器ID，表明包为主控发出
  //   for (int i = 1; i < PAYLOAD_SIZE; i++) {
  //     tx_data[i] = (packet_count + i) & 0xFF;
  //   }

  //   SI24R1_TX_Mode();
  //   SI24R1_TxPacket(tx_data);

  //   // 等待发送完成
  //   uint32_t tx_start = millis();
  //   while (1) {
  //     uint8_t tx_status = SI24R1_Read_Reg(STATUS);
  //     if (tx_status & (TX_DS | MAX_RT)) {
  //       SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
  //       break;
  //     }
  //     if (millis() - tx_start > 500) {
  //       USBSerial.println("TX timeout!");
  //       break;
  //     }
  //     delayMicroseconds(100);
  //   }

  //   SI24R1_RX_Mode();
  //   USBSerial.print("Sent packet [");
  //   USBSerial.print(packet_count++);
  //   USBSerial.println("]");
  //   last_tx_time = millis();
  // }

  // 短延时平衡CPU负载和响应速度
  delay(10);
}

uint8_t SPIx_ReadWriteByte(uint8_t data) { return hspi.transfer(data); }

// 读取寄存器
uint8_t SI24R1_Read_Reg(uint8_t reg) {
  uint8_t value;

  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(reg & 0x1F); // 只取低5位
  value = SPIx_ReadWriteByte(NOP);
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
    *pBuf++ = SPIx_ReadWriteByte(NOP);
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
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE); // 使用带应答的发送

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
}

// 打印状态寄存器信息
void printStatus(uint8_t status) {
  USBSerial.print("RX_DR:");
  USBSerial.print((status & RX_DR) ? "1" : "0");
  USBSerial.print(" TX_DS:");
  USBSerial.print((status & TX_DS) ? "1" : "0");
  USBSerial.print(" MAX_RT:");
  USBSerial.print((status & MAX_RT) ? "1" : "0");
  USBSerial.print(" RX_P_NO:");
  USBSerial.print((status >> 1) & 0x07);
  USBSerial.print(" TX_FULL:");
  USBSerial.println((status & 0x01) ? "1" : "0");
}

// 校验和计算函数
uint8_t calc_checksum(const uint8_t *data, uint16_t len) {
  uint16_t sum = 0;
  for (uint16_t i = 0; i < len; i++) {
    sum += data[i];
  }
  return (uint8_t)(sum & 0xFF);
}

uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info) {
  // 计算校验和
  uint8_t checksum = calc_checksum((uint8_t *)ctrl_signal, sizeof(CtrlSignalTypedef) - 1);
  ctrl_signal->checksum = checksum;

  SI24R1_TX_Mode();
  SI24R1_TxPacket((uint8_t *)ctrl_signal);

  // 等待发送完成
  uint32_t tx_start = millis();
  while (1) {
    uint8_t tx_status = SI24R1_Read_Reg(STATUS);
    if (tx_status & (TX_DS | MAX_RT)) {
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
      break;
    }
    if (millis() - tx_start > 500) {
      USBSerial.println("TX timeout!");
      break;
    }
    delayMicroseconds(100);
  }

  SI24R1_RX_Mode();
  USBSerial.print("Sent packet [");
  USBSerial.print(packet_count++);
  USBSerial.print("]:");
  USBSerial.println(extra_info);
}

uint8_t boot_sensors()
{
  // 发送启动信号
  CtrlSignalTypedef ctrl_signal;
  ctrl_signal.main_id = CONTROLLER_ID;
  ctrl_signal.start_stop = 1; // 启动
  ctrl_signal.pause_resume = 0; // 不暂停
  ctrl_signal.target_id = 0xff; // 广播

  auto result = send_ctrl_signal(&ctrl_signal, "Boot Sensors");

  // TODO: 收集ACK信号，确认传感器是否启动成功

  return result;
}