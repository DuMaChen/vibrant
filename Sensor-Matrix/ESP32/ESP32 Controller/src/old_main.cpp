// #include "Si24R1.h"
// #include <Arduino.h>
// #include <BLE2902.h>
// #include <BLEDevice.h>
// #include <BLEServer.h>
// #include <BLEUtils.h>

// // 全局变量
// uint8_t rx_buffer[PAYLOAD_SIZE];
// uint32_t last_tx_time = 0;
// uint32_t packet_count = 0;
// uint32_t received_count = 0;

// // BLE 配置
// #define bleServerName "ESP32-S3-RF-BLE"
// #define SERVICE_UUID "91bad492-b950-4226-aa2b-4ede9fa42f59"
// #define RF_DATA_CHARACTERISTIC_UUID "cba1d466-344c-4be3-ab3f-189f80dd7518"

// bool deviceConnected = false;
// BLECharacteristic rfDataCharacteristic(RF_DATA_CHARACTERISTIC_UUID,
//                                        BLECharacteristic::PROPERTY_READ |
//                                            BLECharacteristic::PROPERTY_NOTIFY);

// // BLE回调函数
// class MyServerCallbacks : public BLEServerCallbacks {
//   void onConnect(BLEServer *pServer) {
//     deviceConnected = true;
//     USBSerial.println("BLE client connected");
//   };

//   void onDisconnect(BLEServer *pServer) {
//     deviceConnected = false;
//     USBSerial.println("BLE client disconnected");
//     // 断开连接后重新开始广播
//     pServer->getAdvertising()->start();
//   }
// };

// // 打印所有关键寄存器信息
// void printAllRegisters() {
//   USBSerial.println("\n===== Si24R1 Registers =====");
//   USBSerial.printf("CONFIG: 0x%02X\n", SI24R1_Read_Reg(CONFIG));
//   USBSerial.printf("EN_AA: 0x%02X\n", SI24R1_Read_Reg(EN_AA));
//   USBSerial.printf("EN_RXADDR: 0x%02X\n", SI24R1_Read_Reg(EN_RXADDR));
//   USBSerial.printf("SETUP_AW: 0x%02X\n", SI24R1_Read_Reg(SETUP_AW));
//   USBSerial.printf("SETUP_RETR: 0x%02X\n", SI24R1_Read_Reg(SETUP_RETR));
//   USBSerial.printf("RF_CH: 0x%02X\n", SI24R1_Read_Reg(RF_CH));
//   USBSerial.printf("RF_SETUP: 0x%02X\n", SI24R1_Read_Reg(RF_SETUP));
//   USBSerial.printf("STATUS: 0x%02X\n", SI24R1_Read_Reg(STATUS));
//   USBSerial.printf("OBSERVE_TX: 0x%02X\n", SI24R1_Read_Reg(OBSERVE_TX));
//   USBSerial.printf("CD: 0x%02X\n", SI24R1_Read_Reg(CD));

//   uint8_t rx_addr[5];
//   SI24R1_Read_Buf(R_REGISTER | RX_ADDR_P0, rx_addr, 5);
//   USBSerial.print("RX_ADDR_P0: ");
//   for (int i = 0; i < 5; i++)
//     USBSerial.printf("%02X ", rx_addr[i]);
//   USBSerial.println();

//   uint8_t tx_addr[5];
//   SI24R1_Read_Buf(R_REGISTER | TX_ADDR, tx_addr, 5);
//   USBSerial.print("TX_ADDR: ");
//   for (int i = 0; i < 5; i++)
//     USBSerial.printf("%02X ", tx_addr[i]);
//   USBSerial.println();

//   USBSerial.printf("RX_PW_P0: 0x%02X\n", SI24R1_Read_Reg(RX_PW_P0));
//   USBSerial.printf("FIFO_STATUS: 0x%02X\n", SI24R1_Read_Reg(FIFO_STATUS));
//   USBSerial.println("===========================\n");
// }

// void setup() {
//   USBSerial.begin(115200);
//   while (!USBSerial)
//     ; // 等待串口就绪
//   USBSerial.println("ESP32-S3 Si24R1 + BLE Combined Test");

//   // 初始化GPIO
//   pinMode(CE_PIN, OUTPUT);
//   pinMode(CSN_PIN, OUTPUT);

//   digitalWrite(CE_PIN, LOW);
//   digitalWrite(CSN_PIN, HIGH);

//   // 初始化SPI
//   hspi.begin(HSPI_SCK, HSPI_MISO, HSPI_MOSI, CSN_PIN);
//   hspi.setBitOrder(MSBFIRST);
//   hspi.setDataMode(SPI_MODE0);
//   hspi.setFrequency(10000000); // 10MHz SPI速度

//   // 检查并配置Si24R1
//   if (SI24R1_Check()) {
//     USBSerial.println("Si24R1 not detected! Check wiring.");
//     while (1)
//       ;
//   }

//   SI24R1_Config();
//   SI24R1_RX_Mode();

//   USBSerial.println("Si24R1 initialized. Waiting for data...");
//   printAllRegisters(); // 初始化后打印一次寄存器信息

//   // 初始化BLE
//   BLEDevice::init(bleServerName);
//   BLEServer *pServer = BLEDevice::createServer();
//   pServer->setCallbacks(new MyServerCallbacks());

//   BLEService *pService = pServer->createService(SERVICE_UUID);
//   pService->addCharacteristic(&rfDataCharacteristic);
//   rfDataCharacteristic.addDescriptor(new BLE2902());

//   pService->start();
//   BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
//   pAdvertising->addServiceUUID(SERVICE_UUID);
//   pServer->getAdvertising()->start();

//   USBSerial.println("BLE initialized. Waiting for BLE connections...");
// }

// void loop() {
//   // 检查接收状态
//   uint8_t status = SI24R1_Read_Reg(STATUS);

//   if (status & RX_DR) {
//     // 读取接收数据
//     SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);

//     USBSerial.print("Received [");
//     USBSerial.print(received_count++);
//     USBSerial.print("]: ");
//     for (int i = 0; i < PAYLOAD_SIZE; i++) {
//       if (rx_buffer[i] < 0x10)
//         USBSerial.print("0");
//       USBSerial.print(rx_buffer[i], HEX);
//       USBSerial.print(" ");
//     }
//     USBSerial.println();

//     // 如果BLE已连接，发送数据
//     if (deviceConnected) {
//       rfDataCharacteristic.setValue(rx_buffer, PAYLOAD_SIZE);
//       rfDataCharacteristic.notify();
//       USBSerial.println("Data sent via BLE");
//     } else {
//       USBSerial.println("BLE not connected, data not sent");
//     }

//     // 清除状态标志
//     SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);
//   }

//   // 每2秒发送一个测试数据包
//   if (millis() - last_tx_time > 2000) {
//     uint8_t tx_data[PAYLOAD_SIZE];

//     // 填充测试数据
//     for (int i = 0; i < PAYLOAD_SIZE; i++) {
//       tx_data[i] = (packet_count + i) & 0xFF;
//     }

//     SI24R1_TX_Mode();
//     SI24R1_TxPacket(tx_data);

//     // 等待发送完成（最多等待500ms超时）
//     uint32_t tx_start = millis();
//     while (1) {
//       uint8_t tx_status = SI24R1_Read_Reg(STATUS);
//       if (tx_status & (TX_DS | MAX_RT)) { // 发送完成或达到最大重发
//         SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT); // 清除标志
//         break;
//       }
//       if (millis() - tx_start > 500) { // 超时保护
//         USBSerial.println("TX timeout!");
//         break;
//       }
//       delayMicroseconds(100);
//     }

//     SI24R1_RX_Mode();

//     USBSerial.print("Sent packet [");
//     USBSerial.print(packet_count++);
//     USBSerial.println("]");
//     last_tx_time = millis();
//   }

//   // 短暂延时减少CPU负载，同时给BLE处理时间
//   delay(10);
// }

// // SPI单字节读写
// uint8_t SPIx_ReadWriteByte(uint8_t data) { return hspi.transfer(data); }

// // 读取寄存器
// uint8_t SI24R1_Read_Reg(uint8_t reg) {
//   uint8_t value;

//   digitalWrite(CSN_PIN, LOW);
//   SPIx_ReadWriteByte(reg & 0x1F); // 只取低5位
//   value = SPIx_ReadWriteByte(NOP);
//   digitalWrite(CSN_PIN, HIGH);

//   return value;
// }

// // 写入寄存器
// uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value) {
//   uint8_t status;

//   digitalWrite(CSN_PIN, LOW);
//   status = SPIx_ReadWriteByte(W_REGISTER | (reg & 0x1F));
//   SPIx_ReadWriteByte(value);
//   digitalWrite(CSN_PIN, HIGH);

//   return status;
// }

// // 读取数据缓冲区
// uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
//   uint8_t status;

//   digitalWrite(CSN_PIN, LOW);
//   status = SPIx_ReadWriteByte(reg);
//   while (len--) {
//     *pBuf++ = SPIx_ReadWriteByte(NOP);
//   }
//   digitalWrite(CSN_PIN, HIGH);

//   return status;
// }

// // 写入数据缓冲区
// uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
//   uint8_t status;

//   digitalWrite(CSN_PIN, LOW);
//   status = SPIx_ReadWriteByte(reg);
//   while (len--) {
//     SPIx_ReadWriteByte(*pBuf++);
//   }
//   digitalWrite(CSN_PIN, HIGH);

//   return status;
// }

// // 配置Si24R1
// void SI24R1_Config(void) {
//   digitalWrite(CE_PIN, LOW);

//   // 基本配置
//   SI24R1_Write_Reg(W_REGISTER | CONFIG, 0x0F);     // 开启CRC校验, 开启接收模式
//   SI24R1_Write_Reg(W_REGISTER | SETUP_RETR, 0x1A); // 500us + 10次重试
//   SI24R1_Write_Reg(W_REGISTER | FEATURE, 0x07);    // 启用所有功能
//   SI24R1_Write_Reg(W_REGISTER | EN_AA, 0x01);      // 使能P0自动应答
//   SI24R1_Write_Reg(W_REGISTER | EN_RXADDR, 0x01);  // 使能P0数据通道
//   SI24R1_Write_Reg(W_REGISTER | RF_CH, CHANNEL);   // 设置频道
//   SI24R1_Write_Reg(W_REGISTER | RF_SETUP, 0x0F);   // 2Mbps, 0dBm

//   // 设置地址
//   SI24R1_Write_Buf(W_REGISTER | RX_ADDR_P0, (uint8_t *)RX_ADDRESS, 5);
//   SI24R1_Write_Buf(W_REGISTER | TX_ADDR, (uint8_t *)TX_ADDRESS, 5);

//   // 设置有效载荷长度
//   SI24R1_Write_Reg(W_REGISTER | RX_PW_P0, PAYLOAD_SIZE);

//   // 清除状态寄存器
//   SI24R1_Write_Reg(W_REGISTER | STATUS, 0x70);

//   // 清空FIFO
//   digitalWrite(CSN_PIN, LOW);
//   SPIx_ReadWriteByte(FLUSH_TX);
//   digitalWrite(CSN_PIN, HIGH);

//   digitalWrite(CSN_PIN, LOW);
//   SPIx_ReadWriteByte(FLUSH_RX);
//   digitalWrite(CSN_PIN, HIGH);

//   digitalWrite(CE_PIN, HIGH);
// }

// // 检测Si24R1是否存在
// uint8_t SI24R1_Check(void) {
//   uint8_t buf[5] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
//   uint8_t rbuf[5];

//   // 写入测试数据
//   SI24R1_Write_Buf(W_REGISTER | TX_ADDR, buf, 5);

//   // 读取数据
//   SI24R1_Read_Buf(R_REGISTER | TX_ADDR, rbuf, 5);

//   // 比较结果
//   for (int i = 0; i < 5; i++) {
//     if (buf[i] != rbuf[i]) {
//       USBSerial.print("Si24R1 check failed at byte ");
//       USBSerial.println(i);
//       return 1; // 检测失败
//     }
//   }

//   return 0; // 检测成功
// }

// // 发送数据包
// void SI24R1_TxPacket(uint8_t *txbuf) {
//   digitalWrite(CE_PIN, LOW);

//   // 写入数据
//   SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE); // 使用带应答的发送

//   // 启动发送（CE需要至少10us高电平）
//   digitalWrite(CE_PIN, HIGH);
//   delayMicroseconds(100); // 延长CE高电平时间确保发送启动
// }

// // 设置为接收模式
// void SI24R1_RX_Mode(void) {
//   digitalWrite(CE_PIN, LOW);

//   // 配置为接收模式
//   uint8_t config = SI24R1_Read_Reg(CONFIG);
//   config |= 0x01; // PRIM_RX = 1
//   SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

//   // 清空接收缓冲区
//   digitalWrite(CSN_PIN, LOW);
//   SPIx_ReadWriteByte(FLUSH_RX);
//   digitalWrite(CSN_PIN, HIGH);

//   // 清除状态标志
//   SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);

//   digitalWrite(CE_PIN, HIGH);
//   delayMicroseconds(130); // 等待接收模式稳定（手册要求至少130us）
// }

// // 设置为发送模式
// void SI24R1_TX_Mode(void) {
//   digitalWrite(CE_PIN, LOW);

//   // 配置为发送模式
//   uint8_t config = SI24R1_Read_Reg(CONFIG);
//   config &= ~0x01; // PRIM_RX = 0
//   SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

//   // 清空发送缓冲区
//   digitalWrite(CSN_PIN, LOW);
//   SPIx_ReadWriteByte(FLUSH_TX);
//   digitalWrite(CSN_PIN, HIGH);

//   // 清除状态标志
//   SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
// }

// // 打印状态寄存器信息
// void printStatus(uint8_t status) {
//   USBSerial.print("RX_DR:");
//   USBSerial.print((status & RX_DR) ? "1" : "0");
//   USBSerial.print(" TX_DS:");
//   USBSerial.print((status & TX_DS) ? "1" : "0");
//   USBSerial.print(" MAX_RT:");
//   USBSerial.print((status & MAX_RT) ? "1" : "0");
//   USBSerial.print(" RX_P_NO:");
//   USBSerial.print((status >> 1) & 0x07);
//   USBSerial.print(" TX_FULL:");
//   USBSerial.println((status & 0x01) ? "1" : "0");
// }