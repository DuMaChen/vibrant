#ifndef __SPI_H
#define __SPI_H

#include "stm32f10x.h"

#include "stm32f10x_spi.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"

#define SPI_FLAG_RXNE  ((uint16_t)0x0001)  /* SPI_I2S Receive buffer not empty */
#define SPI_FLAG_TXE   ((uint16_t)0x0002)  /* SPI_I2S Transmit buffer empty */

void SPI1_Init(void);
void SPI2_Init(void);

<<<<<<< HEAD
uint8_t SPI2_ReadWriteByte(uint8_t TxData);
=======
u8 SPI2_ReadWriteByte(u8 TxData);
>>>>>>> 05362d2 (feat:进一步改用)
void SPI2_SetSpeed(u8 SpeedSet);

#endif