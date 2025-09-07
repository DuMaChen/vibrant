#ifndef __SPI_H
#define __SPI_H

#include "stm32f10x.h"

#include "stm32f10x_spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"

void SPI1_Init(void);
void SPI2_Init(void);

<<<<<<< HEAD
uint8_t SPI2_ReadWriteByte(uint8_t TxData);
=======
u8 SPI2_ReadWriteByte(u8 TxData);
>>>>>>> 05362d2 (feat:进一步改用)
void SPI2_SetSpeed(u8 SpeedSet);

#endif