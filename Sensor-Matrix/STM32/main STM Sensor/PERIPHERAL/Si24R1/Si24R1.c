/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
    Si24R1.c - Si24R1 Wireless Transceiver Library
    This library provides functions to interface with the Si24R1 wireless
   transceiver module. It includes register definitions, SPI communication
   methods, and configuration functions.

    Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "Si24R1.h"
#include "delay.h"
#include "spi.h"
#include "usart.h"

#include "misc.h"
#include "stm32f10x_exti.h"

#include <stdlib.h>
#include <string.h>

const uint8_t RX_ADDRESS[5] = {0x34, 0x43, 0x10, 0x10, 0x00}; // ????
const uint8_t TX_ADDRESS[5] = {0x34, 0x43, 0x10, 0x10, 0x01}; // ????

// 读取寄存器
uint8_t SI24R1_Read_Reg(uint8_t reg) {
  uint8_t value;

  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  SPIx_ReadWriteByte(reg & 0x1F); // ???5?
  value = SPIx_ReadWriteByte(NOP);
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  return value;
}

// 写寄存器
uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value) {
  uint8_t status;

  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  status = SPIx_ReadWriteByte(W_REGISTER | (reg & 0x1F));
  SPIx_ReadWriteByte(value);
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  return status;
}

// 读缓冲区
uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    *pBuf++ = SPIx_ReadWriteByte(NOP);
  }
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  return status;
}

// 写缓冲区
uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    SPIx_ReadWriteByte(*pBuf++);
  }
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  return status;
}

// 配置Si24R1
void SI24R1_Config(void) {
  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);

  // 配置寄存器:
  SI24R1_Write_Reg(W_REGISTER | SETUP_RETR, 0x00); // 0次重发，不需要重传
  SI24R1_Write_Reg(W_REGISTER | FEATURE, 0x00);
  SI24R1_Write_Reg(W_REGISTER | EN_AA, 0x00);     // 不使能自动应答
  SI24R1_Write_Reg(W_REGISTER | EN_RXADDR, 0x01); // 使能接收地址
  SI24R1_Write_Reg(W_REGISTER | RF_CH, CHANNEL);  // 通道
  SI24R1_Write_Reg(W_REGISTER | RF_SETUP, 0x0F);  // 2Mbps, 0dBm

  // 设置地址
  SI24R1_Write_Buf(W_REGISTER | RX_ADDR_P0, (uint8_t *)RX_ADDRESS, 5);
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, (uint8_t *)TX_ADDRESS, 5);

  // 设置数据宽度为PAYLOAD_SIZE
  SI24R1_Write_Reg(W_REGISTER | RX_PW_P0, PAYLOAD_SIZE);

  // 设置STATUS寄存器, 清除中断标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, 0x70);

  // Init CONFIG
  SI24R1_Write_Reg(W_REGISTER | CONFIG,
                   0x0F); // 0x0F = 0b00001111, PWR_UP=1, PRIM_RX=1, CRC=2 bytes

  // 初始化FIFO
  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  SPIx_ReadWriteByte(FLUSH_TX);
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  SPIx_ReadWriteByte(FLUSH_RX);
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  delay_ms(2); // Waiting for stable CE

  GPIO_SetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
}

// 检查Si24R1是否存在
uint8_t SI24R1_Check(void) {
  uint8_t buf[5] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
  uint8_t rbuf[5];
  // 写TX_ADDR寄存器
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, buf, 5);
  // 读TX_ADDR寄存器
  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, rbuf, 5);
  // 比较
  for (int i = 0; i < 5; i++) {
    if (buf[i] != rbuf[i]) {
      printf("Si24R1 check failed at byte %d\r\n", i);
      return 1; // 不存在
    }
  }

  return 0; // 存在
}

// 发送模式
void SI24R1_TX_Mode(void) {
  // 进入临界区，防止此时外部中断打断 SPI 通信
  NVIC_DisableIRQ(EXTI0_IRQn);

  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);

  // 配置为发送模式 (PRIM_RX = 0)
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config &= ~0x01; 
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 清空发送缓冲区
  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  SPIx_ReadWriteByte(FLUSH_TX);
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  // 清除状态标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT | RX_DR);
  
  // 留出一点点时间让芯片内部状态机切换
  delay_us(20); 
  
  // 此时不解锁，因为马上要发数据
}


// 发送数据包
void SI24R1_TxPacket(uint8_t *txbuf) {
  // 注意：调用此函数前必须已调用 SI24R1_TX_Mode()，此时在锁内

  // 将 32 字节写入 TX FIFO
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE);

  // 触发发射：CE 产生一个大于 10us 的高电平脉冲
  GPIO_SetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
  delay_us(15); 
  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN); // 迅速拉低，节省功耗，芯片会自动完成本次 FIFO 的发送

  uint32_t timeout = 4000; 
  uint8_t status = 0;
  while (1) {
    status = SI24R1_Read_Reg(STATUS);
    if (status & (TX_DS | MAX_RT)) break; // 只要完成或失败都跳出
    if (--timeout == 0) break;
  }
	
	if ((status & MAX_RT) || timeout == 0) {
    SI24R1_Write_Reg(FLUSH_TX, 0);
  }

  // 发射结束，清除标志位
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
}

// 接收模式
void SI24R1_RX_Mode(void) {
  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);

  // 设置为接收模式 (PRIM_RX = 1)
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config |= 0x01; 
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 清除 RX FIFO
  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
  SPIx_ReadWriteByte(FLUSH_RX);
  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

  // 清除所有中断标志位
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);

  // 启动接收
  GPIO_SetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
  
  // 【时序修正】：从 CE 拉高到 PLL 锁定完毕能够接收空中信号，芯片手册规定需 130us。
  // 这个延时必须放在 CE 拉高之后！
  delay_us(130); 

  // 解锁！离开临界区。此时 EXTI0 恢复工作，一旦有信号飞来，立即进入中断。
  NVIC_EnableIRQ(EXTI0_IRQn);
}

//void SI24R1_EnableDualAddressListening(uint8_t *unicast_addr, const uint8_t *broadcast_addr) {
//  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN); // 进入配置模式

//  // 使能P0（单播）和P1（广播）接收通道
//  SI24R1_Write_Reg(W_REGISTER | EN_RXADDR, 0x03); // 0b00000011

//  // 配置P0为单播地址
//  SI24R1_Write_Buf(W_REGISTER | RX_ADDR_P0, unicast_addr, 5);
//  // 配置P1为广播地址
//  SI24R1_Write_Buf(W_REGISTER | RX_ADDR_P1, (uint8_t*)broadcast_addr, 5);

//  // 设置两个通道的数据长度（与 payload 一致）
//  SI24R1_Write_Reg(W_REGISTER | RX_PW_P0, PAYLOAD_SIZE);
//  SI24R1_Write_Reg(W_REGISTER | RX_PW_P1, PAYLOAD_SIZE);

//  // 清除中断标志和FIFO
//  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);
//  GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
//  SPIx_ReadWriteByte(FLUSH_RX);
//  GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

//  GPIO_SetBits(SI24R1_CE_PORT, SI24R1_CE_PIN); // 进入接收模式
//}

// 进入掉电模式
void SI24R1_EnterPowerDown(void) {
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config &= ~(1 << 1); // PWR_UP=0
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);
  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
}

// 配置Si24R1使用的GPIO引脚
void GPIO_Configuration(void) {
  GPIO_InitTypeDef GPIO_InitStructure;
  EXTI_InitTypeDef EXTI_InitStructure;
  NVIC_InitTypeDef NVIC_InitStructure;

  // 使能GPIO和AFIO时钟（所有涉及的外设GPIO均在此处使能）
  RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB |
                             RCC_APB2Periph_AFIO,
                         ENABLE);

  // 1. Si24R1控制引脚配置
  // CE引脚（PA0）：输出，控制收发模式切换
  GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0;
  GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
  GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(GPIOA, &GPIO_InitStructure);

  // CSN引脚（PA1）：SPI片选，输出
  GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1;
  GPIO_Init(GPIOA, &GPIO_InitStructure);

  // 2. Si24R1中断引脚配置（IRQ：PB0）
  GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0;
  GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU; // 上拉输入，检测下降沿中断
  GPIO_Init(GPIOB, &GPIO_InitStructure);

  // 3. 配置EXTI中断（IRQ引脚映射）
  GPIO_EXTILineConfig(GPIO_PortSourceGPIOB, GPIO_PinSource0);
  EXTI_InitStructure.EXTI_Line = EXTI_Line0;
  EXTI_InitStructure.EXTI_Mode = EXTI_Mode_Interrupt;
  EXTI_InitStructure.EXTI_Trigger =
      EXTI_Trigger_Falling; // 下降沿触发（Si24R1中断输出为低有效）
  EXTI_InitStructure.EXTI_LineCmd = ENABLE;
  EXTI_Init(&EXTI_InitStructure);

  // 4. 配置NVIC中断优先级
  NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4); // 4位全部用于抢占优先级
  NVIC_InitStructure.NVIC_IRQChannel = EXTI0_IRQn;
  NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2; // Si24R1 接收中断优先级中等，第一时间把数据搬进内存队列
  NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0x00; // 子优先级0
  NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
  NVIC_Init(&NVIC_InitStructure);

  // 初始化引脚状态
  GPIO_ResetBits(GPIOA, GPIO_Pin_0); // CE初始低电平（待机）
  GPIO_SetBits(GPIOA, GPIO_Pin_1);   // CSN初始高电平（SPI未选中）
}

// SPIx读取写入一个字节
uint8_t SPIx_ReadWriteByte(uint8_t data) {
  while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET)
    ;
  SPI_I2S_SendData(SPI1, data);

  while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) == RESET)
    ;
  return SPI_I2S_ReceiveData(SPI1);
}

// 打印接收的数据包
void Si24R1_Print_Packet(uint8_t *pBuf) {
  SI24R1_Read_Buf(R_RX_PAYLOAD, pBuf, PAYLOAD_SIZE);

  printf("Received: ");
  for (int i = 0; i < PAYLOAD_SIZE; i++) {
    if (pBuf[i] < 0x10)
      printf("0");
    printf("%X ", pBuf[i]);
  }
  printf("\r\n");
}

// FOR TEST: 打印状态寄存器
void SI24R1_Print_Status(uint8_t status) {
  printf("RX_DR:%s TX_DS:%s MAX_RT:%s RX_P_NO:%d TX_FULL:%s\r\n",
         (status & RX_DR) ? "1" : "0", (status & TX_DS) ? "1" : "0",
         (status & MAX_RT) ? "1" : "0", (status >> 1) & 0x07,
         (status & 0x01) ? "1" : "0");
}

// FOR TEST: 打印所有寄存器
void SI24R1_Print_Registers(void) {
  printf("CONFIG: 0x%02X\n", SI24R1_Read_Reg(CONFIG));
  printf("EN_AA: 0x%02X\n", SI24R1_Read_Reg(EN_AA));
  printf("EN_RXADDR: 0x%02X\n", SI24R1_Read_Reg(EN_RXADDR));
  printf("SETUP_RETR: 0x%02X\n", SI24R1_Read_Reg(SETUP_RETR));
  printf("RF_CH: 0x%02X\n", SI24R1_Read_Reg(RF_CH));
  printf("RF_SETUP: 0x%02X\n", SI24R1_Read_Reg(RF_SETUP));
  printf("STATUS: 0x%02X\n", SI24R1_Read_Reg(STATUS));
  printf("OBSERVE_TX: 0x%02X\n", SI24R1_Read_Reg(OBSERVE_TX));
  printf("FIFO_STATUS: 0x%02X\n", SI24R1_Read_Reg(FIFO_STATUS));

  uint8_t addr[5];
  SI24R1_Read_Buf(R_REGISTER | RX_ADDR_P0, addr, 5);
  printf("RX_ADDR_P0: %02X %02X %02X %02X %02X\n", addr[0], addr[1], addr[2],
         addr[3], addr[4]);

  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, addr, 5);
  printf("TX_ADDR: %02X %02X %02X %02X %02X\n", addr[0], addr[1], addr[2],
         addr[3], addr[4]);

  printf("RX_PW_P0: 0x%02X\n", SI24R1_Read_Reg(RX_PW_P0));
}

void SI24R1_TxPacketNonBlock(uint8_t *txbuf) {
  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE);
  GPIO_SetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
  delay_us(20); // 触发发送
  GPIO_ResetBits(SI24R1_CE_PORT, SI24R1_CE_PIN);
  // 不等待ACK，直接切回接收模式（后续由中断处理可能的重发）
  SI24R1_RX_Mode();
}

void SI24R1_GenerateUnicastAddr(uint8_t *addr) {
  if (addr == NULL) return;

  // 生成随机地址（0x01-0xFE，避免全0或与广播地址冲突）
  do {
    for (uint8_t i = 0; i < 5; i++) {
      addr[i] = (uint8_t)(rand() % 0xFE + 1);
    }
  } while (memcmp(addr, RX_ADDRESS, 5) == 0); // 确保与广播地址不同
}