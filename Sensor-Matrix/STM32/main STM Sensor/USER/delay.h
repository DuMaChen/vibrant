#ifndef __DELAY_H
#define __DELAY_H

#include <stdint.h>


extern uint32_t nowtime;//100us延时
void delay_init(void);
void delay_ms(uint16_t nms);
void delay_us(uint32_t nus);
void Initial_Timer3(void);

#endif /* __DELAY_H */