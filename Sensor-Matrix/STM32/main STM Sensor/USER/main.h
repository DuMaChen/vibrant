/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller

        Version 1.1.0, 260128

        main.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef MAIN_H
#define MAIN_H

#include "icm45686_typedef.h"
#include <stdint.h>

// STM32F103引脚定义
#define CE_PIN GPIO_Pin_0
#define CE_PORT GPIOA
#define CSN_PIN GPIO_Pin_1
#define CSN_PORT GPIOA

// 射频通信属性
#define PAYLOAD_SIZE 32
#define CHANNEL 40

#define RX_QUEUE_SIZE 15 // 接收数据包队列大小
#define TX_QUEUE_SIZE 32

// 接收数据包队列
typedef struct {
  uint8_t data[RX_QUEUE_SIZE][PAYLOAD_SIZE];
  uint16_t head;
  uint16_t tail;
} rx_queue_t;

typedef struct {
  uint8_t data[TX_QUEUE_SIZE][PAYLOAD_SIZE]; // 缓存的数据包
  uint32_t seq_num[TX_QUEUE_SIZE];           // 每个数据包的序列号
  uint32_t timestamp[TX_QUEUE_SIZE];         // 发送时间戳
  uint16_t head;
  uint16_t tail;
  uint16_t count; // 当前队列中的数据包数量
} tx_queue_t;

// 设备通信状态机（新增）
typedef enum {
  DEV_STATE_NOT_INITIALIZED = 0, // 未配对
  DEV_STATE_IDLE = 1,            // 空闲（已配对）
  DEV_STATE_HANDSHAKE = 2,       // SYN三次握手阶段
  DEV_STATE_WAIT_CONFIRM = 3,    // 等待主控二次确认（START/RESUME后）
  DEV_STATE_RECORDING = 4,       // 已确认录制
  DEV_STATE_PAUSED = 5,          // 暂停状态
  DEV_STATE_ARMED = 6,           // 准备就绪
} DeviceState;

extern uint32_t confirm_timeout;     // 确认超时计数器
extern uint32_t handshake_seq;       // 保存第二次握手包的序列号，用于超时重传
extern uint32_t keepalive_timestamp; // 保活计时器
extern uint8_t nak_retry_count;      // NAK Request重传计数

void EXTI0_IRQHandler(void);
uint8_t rx_queue_put(rx_queue_t *q, const uint8_t *data);
uint8_t rx_queue_get(rx_queue_t *q, uint8_t *data);
uint8_t initialize(void);
void tx_queue_init(tx_queue_t *q);
uint8_t tx_queue_put(tx_queue_t *q, const uint8_t *data, uint32_t seq_num,
                     uint32_t timestamp);
uint8_t tx_queue_get(tx_queue_t *q, uint8_t *data, uint32_t *seq_num,
                     uint32_t *timestamp);
uint8_t tx_queue_get_by_seq(tx_queue_t *q, uint32_t seq_num, uint8_t *data);
uint8_t tx_queue_remove_oldest(tx_queue_t *q);
uint16_t tx_queue_count(tx_queue_t *q);
void tx_queue_clear(tx_queue_t *q);

#endif