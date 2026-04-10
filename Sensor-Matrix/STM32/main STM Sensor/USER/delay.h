/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
	delay.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef __DELAY_H
#define __DELAY_H

#include "misc.h"
#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_tim.h"
#include <stdint.h>

extern uint32_t nowtime; // 100us延时

void delay_init(void);
void delay_ms(uint32_t nms);
void delay_us(uint32_t nus);
uint32_t GetSystemTime(void);
void Initial_Timer3(void);
uint32_t get_local_micros(void);
uint32_t get_global_micros(void);

#endif /* __DELAY_H */