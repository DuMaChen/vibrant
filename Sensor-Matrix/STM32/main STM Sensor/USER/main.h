#ifndef MAIN_H
#define MAIN_H

#include <stdint.h>



// 射频通信属性
#define PAYLOAD_SIZE 64
#define CHANNEL 40


// ????


void EXTI0_IRQHandler(void);
uint8_t analyze_control_signal(uint8_t *rx_buf, uint8_t len);

#endif