/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 

  Si24R1.h - Header file for Si24R1 library.
  This library provides functions to interface with the Si24R1 wireless
  transceiver module. It includes register definitions, SPI communication
  methods, and configuration functions.

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef SI24R1_H
#define SI24R1_H

#include "main.h"
#include <stdint.h>

// Si24R1 寄存器定义(等价于nRF24l01)
#define CONFIG 0x00
#define EN_AA 0x01
#define EN_RXADDR 0x02
#define SETUP_AW 0x03
#define SETUP_RETR 0x04
#define RF_CH 0x05
#define RF_SETUP 0x06
#define STATUS 0x07
#define OBSERVE_TX 0x08
#define CD 0x09
#define RX_ADDR_P0 0x0A
#define RX_ADDR_P1 0x0B
#define RX_ADDR_P2 0x0C
#define RX_ADDR_P3 0x0D
#define RX_ADDR_P4 0x0E
#define RX_ADDR_P5 0x0F
#define TX_ADDR 0x10
#define RX_PW_P0 0x11
#define RX_PW_P1 0x12
#define RX_PW_P2 0x13
#define RX_PW_P3 0x14
#define RX_PW_P4 0x15
#define RX_PW_P5 0x16
#define FIFO_STATUS 0x17
#define DYNPD 0x1C
#define FEATURE 0x1D

#define TX_EMPTY                                                               \
  ((uint8_t)0x10) // 发送FIFO空标志（bit4）：1=发送FIFO为空，0=非空
#define TX_FULL ((uint8_t)0x20) // 发送FIFO满标志（bit5）：1=发送FIFO满，0=未满
#define RX_EMPTY                                                               \
  ((uint8_t)0x01) // 接收FIFO空标志（bit0）：1=接收FIFO为空，0=非空
#define RX_FULL ((uint8_t)0x02) // 接收FIFO满标志（bit1）：1=接收FIFO满，0=未满

#define R_REGISTER 0x00
#define W_REGISTER 0x20
#define R_RX_PAYLOAD 0x61
#define W_TX_PAYLOAD 0xA0
#define FLUSH_TX 0xE1
#define FLUSH_RX 0xE2
#define REUSE_TX_PL 0xE3
#define R_RX_PL_WID 0x60
#define W_ACK_PAYLOAD 0xA8
#define W_TX_PAYLOAD_NOACK 0xB0
#define NOP 0xFF

// Si24R1 状态寄存器位定义
#define RX_DR 0x40
#define TX_DS 0x20
#define MAX_RT 0x10

// Si24R1引脚定义
#define SI24R1_CE_PIN GPIO_Pin_0
#define SI24R1_CE_PORT GPIOA
#define SI24R1_CSN_PIN GPIO_Pin_1
#define SI24R1_CSN_PORT GPIOA

void GPIO_Configuration(void);
uint8_t SPIx_ReadWriteByte(uint8_t data);

// Si24R1读写寄存器、通信方法
uint8_t SI24R1_Read_Reg(uint8_t reg);
uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value);
uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len);
uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len);
void SI24R1_Config(void);
uint8_t SI24R1_Check(void);
void SI24R1_TxPacket(uint8_t *txbuf);
void SI24R1_RX_Mode(void);
//void SI24R1_EnableDualAddressListening(uint8_t *unicast_addr, const uint8_t *broadcast_addr);
void SI24R1_TX_Mode(void);
void SI24R1_EnterPowerDown(void);
void SI24R1_Print_Status(uint8_t status);
void SI24R1_Print_Registers(void);
void Si24R1_Print_Packet(uint8_t *pBuf);
void SI24R1_TxPacketNonBlock(uint8_t *txbuf);
void SI24R1_GenerateUnicastAddr(uint8_t *addr);

#endif