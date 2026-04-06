/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
	delay.c

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "delay.h"

uint32_t nowtime = 0;
static uint8_t fac_us = 0;  // us延时倍乘数
static uint16_t fac_ms = 0; // ms延时倍乘数

void delay_init() {
  SysTick_CLKSourceConfig(SysTick_CLKSource_HCLK_Div8); // 选择外部时钟  HCLK/8
  fac_us = SystemCoreClock / 8000000;                   // 为系统时钟的1/8
  fac_ms = (u16)fac_us * 1000; // 非ucos下,代表每个ms需要的systick时钟数
}

void delay_ms(uint32_t nms) {
  uint32_t temp;
  SysTick->LOAD = (uint32_t)nms * fac_ms;   // 时间加载(SysTick->LOAD为24bit)
  SysTick->VAL = 0x00;                      // 清空计数器
  SysTick->CTRL |= SysTick_CTRL_ENABLE_Msk; // 开始倒数
  do {
    temp = SysTick->CTRL;
  } while (temp & 0x01 && !(temp & (1 << 16))); // 等待时间到达
  SysTick->CTRL &= ~SysTick_CTRL_ENABLE_Msk; // 关闭计数器
  SysTick->VAL = 0X00;                       // 清空计数器
}

void delay_us(uint32_t nus) {
  uint32_t temp;
  SysTick->LOAD = nus * fac_us;             // 时间加载
  SysTick->VAL = 0x00;                      // 清空计数器
  SysTick->CTRL |= SysTick_CTRL_ENABLE_Msk; // 开始倒数
  do {
    temp = SysTick->CTRL;
  } while (temp & 0x01 && !(temp & (1 << 16))); // 等待时间到达
  SysTick->CTRL &= ~SysTick_CTRL_ENABLE_Msk; // 关闭计数器
  SysTick->VAL = 0X00;                       // 清空计数器
}

uint32_t GetSystemTime(void) { return nowtime; }

void Initial_Timer3(void) {
  TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
  NVIC_InitTypeDef NVIC_InitStructure;
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

  TIM_DeInit(TIM3);
  TIM_TimeBaseStructure.TIM_Period = 1000 - 1; // 修改此处：1000/1000000 = 1ms
  TIM_TimeBaseStructure.TIM_Prescaler = 72 - 1; 
  TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
  TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
  TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);

  // TIM_ClearITPendingBit(TIM3, TIM_IT_Update);
  TIM_ClearFlag(TIM3, TIM_FLAG_Update);
  TIM_ITConfig(TIM3, TIM_IT_Update, ENABLE);
  // TIM_ARRPreloadConfig(TIM3, ENABLE);
  /* TIM2 enable counter */
  TIM_Cmd(TIM3, ENABLE);
  NVIC_PriorityGroupConfig(NVIC_PriorityGroup_1);
  NVIC_InitStructure.NVIC_IRQChannel = TIM3_IRQn;
  NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
  NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
  NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
  NVIC_Init(&NVIC_InitStructure);
}
void TIM3_IRQHandler(void) {
  if (TIM_GetITStatus(TIM3, TIM_IT_Update) != RESET) //??TIM2????????
  {
    nowtime++;
    TIM_ClearITPendingBit(TIM3, TIM_IT_Update); //??TIMx??????
    TIM_ClearFlag(TIM3, TIM_FLAG_Update);       //?????
  }
}