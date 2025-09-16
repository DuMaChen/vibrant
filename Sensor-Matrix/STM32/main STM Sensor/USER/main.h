#ifndef MAIN_H
#define MAIN_H

#include <stdint.h>
#include "icm45686_typedef.h"

// STM32F103引脚定义
#define CE_PIN GPIO_Pin_0
#define CE_PORT GPIOA
#define CSN_PIN GPIO_Pin_1
#define CSN_PORT GPIOA

// 射频通信属性
#define PAYLOAD_SIZE 32
#define CHANNEL 40

// 此传感器ID
#define SENSOR_ID 0x01

#define RX_QUEUE_SIZE 15 // 接收数据包队列大小

// 接收数据包队列
typedef struct {
  uint8_t data[RX_QUEUE_SIZE][PAYLOAD_SIZE];
  uint16_t head;
  uint16_t tail;
} rx_queue_t;

static uint32_t current_seq = 0;

void EXTI0_IRQHandler(void);
uint8_t rx_queue_put(rx_queue_t *q, const uint8_t *data);
uint8_t rx_queue_get(rx_queue_t *q, uint8_t *data);
uint8_t initialize(void);

#endif