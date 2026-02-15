/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
	usart.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef __USART_H
#define __USART_H

#include "stm32f10x_usart.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_exti.h"
#include "stm32f10x_rcc.h"
#include "misc.h"

#include <stdio.h>

#define PRINT_RINGBUF_SIZE 256  // 环形缓冲区大小

// 环形缓冲区结构
typedef struct {
    uint8_t buffer[PRINT_RINGBUF_SIZE];
    volatile uint16_t head;
    volatile uint16_t tail;
} ring_buffer_t;

void USART1_Init(uint32_t baudrate);
int fputc(int ch, FILE *f);
void USART1_SendNonBlocking(const uint8_t *data, uint16_t len);
uint16_t USART1_GetFreeSpace(void);
void USART1_IRQHandler(void);

// 环形缓冲区操作函数
void ringbuf_init(ring_buffer_t *rb);
uint16_t ringbuf_put(ring_buffer_t *rb, const uint8_t *data, uint16_t len);
uint16_t ringbuf_get(ring_buffer_t *rb, uint8_t *data, uint16_t len);
uint16_t ringbuf_available(ring_buffer_t *rb);
uint16_t ringbuf_free(ring_buffer_t *rb);

#endif