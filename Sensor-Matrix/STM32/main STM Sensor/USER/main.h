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

void EXTI0_IRQHandler(void);
uint8_t initialize(void);

#endif