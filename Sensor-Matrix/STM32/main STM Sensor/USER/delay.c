/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 2.0.0, 260407
	
	delay.c

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "delay.h"

uint32_t nowtime = 0;
static uint8_t fac_us = 0;  // us延时倍乘数
static uint16_t fac_ms = 0; // ms延时倍乘数

volatile uint32_t time_offset_us;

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

volatile uint32_t tim3_overflows = 0; // 记录溢出次数

void Initial_Timer3(void) {
  TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
  NVIC_InitTypeDef NVIC_InitStructure;
  
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);
  TIM_DeInit(TIM3);
  
  // 核心修改：1微秒计一次数，计满65535（约65.5ms）才中断一次
  TIM_TimeBaseStructure.TIM_Period = 0xFFFF;    // 设为最大值 65535
  TIM_TimeBaseStructure.TIM_Prescaler = 72 - 1; // 分频后为 1MHz (即 1us 步长)
  TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
  TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
  TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);

  TIM_ClearFlag(TIM3, TIM_FLAG_Update);
  TIM_ITConfig(TIM3, TIM_IT_Update, ENABLE);
  
  TIM_Cmd(TIM3, ENABLE);
  
  NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4); // 4位全部用于抢占优先级
  NVIC_InitStructure.NVIC_IRQChannel = TIM3_IRQn;
  NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0; // TIM3最高优先级，不允许被打断
  NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
  NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
  NVIC_Init(&NVIC_InitStructure);
}

void TIM3_IRQHandler(void) {
  if (TIM_GetITStatus(TIM3, TIM_IT_Update) != RESET) {
    tim3_overflows++; // 约每 65.5ms 递增一次
    TIM_ClearITPendingBit(TIM3, TIM_IT_Update);
  }
}

// 获取 STM32 本地上电以来的精确微秒数
uint32_t get_local_micros(void) {
  uint32_t overflows;
  uint16_t cnt;
  
  // 双重读取校验，防止在读取瞬间发生中断导致数值拼接错位
  do {
    overflows = tim3_overflows;
    cnt = TIM3->CNT;
  } while (overflows != tim3_overflows);
  
  // 拼接成 32位 微秒时间 (overflows << 16 等价于 overflows * 65536)
  return (overflows << 16) | cnt;
}

// 供业务逻辑随时调用的“全网统一微秒时间”
uint32_t get_global_micros(void) {
		return get_local_micros() + time_offset_us;
}