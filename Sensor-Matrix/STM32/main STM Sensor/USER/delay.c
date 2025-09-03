#include "delay.h"


static volatile uint32_t system_time_ms = 0;  // ??????(??)

void SysTick_Handler(void)
{
    system_time_ms++;  // ???????
}

void Delay_Init()
{
    // ?? SysTick ? 1ms ??
    if (SysTick_Config(SystemCoreClock / 1000))
    {
        // ????
        while (1);
    }
    
    // ?? SysTick ?????
    NVIC_SetPriority(SysTick_IRQn, 0);
}

void Delay_ms(uint32_t nms)
{
    uint32_t start = system_time_ms;
    while ((system_time_ms - start) < nms)
    {
        // ????????
    }
}

void Delay_us(uint32_t nus)
{
    uint32_t ticks = nus * (SystemCoreClock / 1000000); // 理论周期数（72MHz下为72ticks/us）
    uint32_t start = SysTick->VAL; // 利用SysTick计数器提高精度
    
    // 等待足够的周期数（考虑指令开销，适当减少目标值）
    while ((start - SysTick->VAL) % SysTick->LOAD < ticks - 10); 
}

uint32_t GetSystemTime(void)
{
    return system_time_ms;  // ????????(??)
}