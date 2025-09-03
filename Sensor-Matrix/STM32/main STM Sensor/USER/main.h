#ifndef MAIN_H
#define MAIN_H

#include <stdint.h>
#include "mpu9250_typedef.h"

// STM32F103引脚定义
#define CE_PIN GPIO_Pin_0
#define CE_PORT GPIOA
#define CSN_PIN GPIO_Pin_1
#define CSN_PORT GPIOA

// 射频通信属性
#define PAYLOAD_SIZE 32
#define CHANNEL 40


// ????


void EXTI0_IRQHandler(void);
void Read_Cal_Halman(MPU9250_DataTypedef* mpu9250_data);


#endif