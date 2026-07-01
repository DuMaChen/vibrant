/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller
	
	Version 2.0.0, 260128 
	
	Si24R1.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef SI24R1_H_
#define SI24R1_H_

#include <stdint.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_timer.h"
// Si24R1寄存器定义 (兼容nRF24L01+)
#define CONFIG          0x00
#define EN_AA           0x01
#define EN_RXADDR       0x02
#define SETUP_AW        0x03
#define SETUP_RETR      0x04
#define RF_CH           0x05
#define RF_SETUP        0x06
#define STATUS          0x07
#define OBSERVE_TX      0x08
#define CD              0x09
#define RX_ADDR_P0      0x0A
#define RX_ADDR_P1      0x0B
#define RX_ADDR_P2      0x0C
#define RX_ADDR_P3      0x0D
#define RX_ADDR_P4      0x0E
#define RX_ADDR_P5      0x0F
#define TX_ADDR         0x10
#define RX_PW_P0        0x11
#define RX_PW_P1        0x12
#define RX_PW_P2        0x13
#define RX_PW_P3        0x14
#define RX_PW_P4        0x15
#define RX_PW_P5        0x16
#define FIFO_STATUS     0x17
#define DYNPD           0x1C
#define FEATURE         0x1D

// 指令定义
#define R_REGISTER      0x00
#define W_REGISTER      0x20
#define R_RX_PAYLOAD    0x61
#define W_TX_PAYLOAD    0xA0
#define FLUSH_TX        0xE1
#define FLUSH_RX        0xE2
#define REUSE_TX_PL     0xE3
#define R_RX_PL_WID     0x60
#define W_ACK_PAYLOAD   0xA8
#define W_TX_PAYLOAD_NOACK 0xB0
#define SI24R1_NOP            0xFF

// 状态标志
#define RX_DR           0x40
#define TX_DS           0x20
#define MAX_RT          0x10

// ESP32-P4 引脚定义 (Waveshare ESP32-P4-WIFI6)
#define CE_PIN          6    // 空闲GPIO，可改用 GPIO20/21
#define CSN_PIN         5    // 空闲GPIO，可改用 GPIO20/21
#define IRQ_PIN         12   // Si24R1 IRQ Pin

// 通信参数 (必须与STM32设置一致)
#define PAYLOAD_SIZE    32   // 最大数据包长度
#define CHANNEL         40
const uint8_t RX_ADDRESS[5] = {0x34, 0x43, 0x10, 0x10, 0x01}; // 接收地址
const uint8_t TX_ADDRESS[5] = {0x34, 0x43, 0x10, 0x10, 0x00}; // 发送地址

// SPI 设置 (使用 ESP32-P4 默认 GPSPI2)
extern spi_device_handle_t g_spi_handle;
void SI24R1_Init_SPI(void);
#define SPI_SCK         36   // P4 默认 SPI SCK
#define SPI_MISO        33   // P4 默认 SPI MISO
#define SPI_MOSI        32   // P4 默认 SPI MOSI

// 函数声明
uint8_t SPIx_ReadWriteByte(uint8_t data);
uint8_t SI24R1_Read_Reg(uint8_t reg);
uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value);
uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len);
uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len);
void SI24R1_Config(void);
uint8_t SI24R1_Check(void);
void SI24R1_TxPacket(uint8_t *txbuf);
void SI24R1_RX_Mode(void);
void SI24R1_TX_Mode(void);
void SI24R1_Print_Status(uint8_t status);
void SI24R1_Print_Registers(void);


#endif /* SI24R1_H_ */