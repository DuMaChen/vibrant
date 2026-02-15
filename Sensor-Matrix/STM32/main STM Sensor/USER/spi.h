/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
	spi.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef __SPI_H
#define __SPI_H

#include "stm32f10x.h"

#include "stm32f10x_spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"

void SPI1_Init(void);
void SPI2_Init(void);

uint8_t SPI2_ReadWriteByte(uint8_t TxData);
void SPI2_SetSpeed(uint8_t SpeedSet);

#endif