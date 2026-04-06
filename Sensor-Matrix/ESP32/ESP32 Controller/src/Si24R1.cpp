#include <Arduino.h>
#include <SPI.h>
#include <cstdint>
#include "Si24R1.h"

 // 全局SPI互斥锁
extern SemaphoreHandle_t g_spi_mutex;

void SI24R1_Config(void) {
  digitalWrite(CE_PIN, LOW);

  // 基本配置
  SI24R1_Write_Reg(W_REGISTER | CONFIG, 0x0F);     // 开启CRC校验,开启接收模块
  SI24R1_Write_Reg(W_REGISTER | SETUP_RETR, 0x1A); // 500us +10次重传
  SI24R1_Write_Reg(W_REGISTER | FEATURE,
                   0x07); // 使能动态载荷, 使能ACK载荷, 使能动态ACK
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


uint8_t SPIx_ReadWriteByte(uint8_t data) { return hspi.transfer(data); }

// 读取寄存器
uint8_t SI24R1_Read_Reg(uint8_t reg) {
  uint8_t value;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  digitalWrite(CSN_PIN, LOW);
  SPIx_ReadWriteByte(reg & 0x1F);
  value = SPIx_ReadWriteByte(SI24R1_NOP);
  digitalWrite(CSN_PIN, HIGH);
  xSemaphoreGive(g_spi_mutex);

  return value;
}

// 写入寄存器
uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value) {
  uint8_t status;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  digitalWrite(CSN_PIN, LOW);
  status = SPIx_ReadWriteByte(W_REGISTER | (reg & 0x1F));
  SPIx_ReadWriteByte(value);
  digitalWrite(CSN_PIN, HIGH);
  xSemaphoreGive(g_spi_mutex);

  return status;
}

// 读取数据缓冲区
uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  digitalWrite(CSN_PIN, LOW);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    *pBuf++ = SPIx_ReadWriteByte(SI24R1_NOP);
  }
  digitalWrite(CSN_PIN, HIGH);
  xSemaphoreGive(g_spi_mutex);

  return status;
}

// 写入数据缓冲区
uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  digitalWrite(CSN_PIN, LOW);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    SPIx_ReadWriteByte(*pBuf++);
  }
  digitalWrite(CSN_PIN, HIGH);
  xSemaphoreGive(g_spi_mutex);

  return status;
}

// 配置Si24R1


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
  // TX_Mode 已经拉低过 CE 并 Flush 过 TX，不要重复操作浪费 SPI 周期
  
  // 写入数据
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE);

  // 启动发送（手册要求CE高电平至少10us）
  digitalWrite(CE_PIN, HIGH);
  delayMicroseconds(15); 
  digitalWrite(CE_PIN, LOW); // 立刻拉低，芯片依然会完成当前FIFO中的发送，这叫单次发送模式

  // 必须等待发送完成中断，否则立刻进入 RX_Mode 会掐断电磁波！
  // 32字节@2Mbps 发送约需 130~160us 
  uint32_t wait_start = micros();
  while ((SI24R1_Read_Reg(STATUS) & TX_DS) == 0) {
    if (micros() - wait_start > 500) { // 500us 超时，防止硬件假死导致死循环
      break; 
    }
  }

  // 发射结束，清除发送完成标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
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
  delayMicroseconds(20);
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
  safe_println("RX_ADDR_P0: %02X %02X %02X %02X %02X", addr[0], addr[1],
               addr[2], addr[3], addr[4]);

  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, addr, 5);
  safe_println("TX_ADDR: %02X %02X %02X %02X %02X", addr[0], addr[1], addr[2],
               addr[3], addr[4]);

  safe_println("RX_PW_P0: 0x%02X", SI24R1_Read_Reg(RX_PW_P0));
}