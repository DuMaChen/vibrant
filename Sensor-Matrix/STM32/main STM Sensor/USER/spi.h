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