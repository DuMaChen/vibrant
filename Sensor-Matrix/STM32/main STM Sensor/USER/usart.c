/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.0, 260128 
	
	usart.c

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "usart.h"

// 定义打印环形缓冲区
ring_buffer_t print_rb;
static volatile uint8_t usart_tx_busy = 0; // 发送忙标志

void USART1_Init(uint32_t baudrate)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    USART_InitTypeDef USART_InitStructure;
    NVIC_InitTypeDef NVIC_InitStructure;
    
    // 初始化环形缓冲区
    ringbuf_init(&print_rb);
    
    // 使能USART1和GPIOA时钟
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1 | RCC_APB2Periph_GPIOA, ENABLE);
    
    // 配置USART1 Tx (PA9) 为推挽输出
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_9;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    
    // 配置USART1 Rx (PA10) 为浮空输入
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    
    // USART1配置
    USART_InitStructure.USART_BaudRate = baudrate;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART1, &USART_InitStructure);
    
    // 配置USART1发送完成中断
    USART_ITConfig(USART1, USART_IT_TC, ENABLE);
    
    // 配置NVIC
		NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4); // 4位全部用于抢占优先级
    NVIC_InitStructure.NVIC_IRQChannel = USART1_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 5; // 串口打印属于低贱任务，闲时慢慢打即可
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
    
    // 使能USART1
    USART_Cmd(USART1, ENABLE);
}

// 启动串口发送（如果空闲）
void usart_start_tx(void)
{
    if (!usart_tx_busy && ringbuf_available(&print_rb) > 0) {
        uint8_t tx_byte;
        ringbuf_get(&print_rb, &tx_byte, 1);
        USART_SendData(USART1, tx_byte);
        usart_tx_busy = 1;
    }
}

// 重定向printf到USART1（非阻塞版本）
int fputc(int ch, FILE *f)
{
	// 1. 关闭串口中断，进入临界区，防止此时 TC 中断触发
    USART_ITConfig(USART1, USART_IT_TC, DISABLE);
    // 2. 将字符放入环形缓冲区
    ringbuf_put(&print_rb, (uint8_t *)&ch, 1);
    
    // 3. 如果发送处于空闲状态，则手动“点火”触发第一个字节发送
    if (!usart_tx_busy) {
        usart_tx_busy = 1;
        uint8_t tx_byte;
        ringbuf_get(&print_rb, &tx_byte, 1);
        USART_SendData(USART1, tx_byte); 
    }
    
    // 4. 重新打开串口中断，离开临界区
    USART_ITConfig(USART1, USART_IT_TC, ENABLE);
    
    return ch;
}

// USART1中断服务函数
void USART1_IRQHandler(void)
{
    if (USART_GetITStatus(USART1, USART_IT_TC) != RESET) {
        // 清除中断标志
        USART_ClearITPendingBit(USART1, USART_IT_TC);
        
        // 检查环形缓冲区是否有更多数据
        if (ringbuf_available(&print_rb) > 0) {
            // 从环形缓冲区获取一个字节并发送
            uint8_t tx_byte;
            ringbuf_get(&print_rb, &tx_byte, 1);
            USART_SendData(USART1, tx_byte);
        } else {
            // 没有更多数据，标记发送完成
            usart_tx_busy = 0;
        }
    }
}

// 环形缓冲区初始化
void ringbuf_init(ring_buffer_t *rb)
{
    rb->head = 0;
    rb->tail = 0;
}

// 向环形缓冲区写入数据
uint16_t ringbuf_put(ring_buffer_t *rb, const uint8_t *data, uint16_t len)
{
    uint16_t i;
    for (i = 0; i < len; i++) {
        if (((rb->head + 1) % PRINT_RINGBUF_SIZE) == rb->tail) {
            // 缓冲区已满
            break;
        }
        rb->buffer[rb->head] = data[i];
        rb->head = (rb->head + 1) % PRINT_RINGBUF_SIZE;
    }
    return i; // 返回实际写入的字节数
}

// 从环形缓冲区读取数据
uint16_t ringbuf_get(ring_buffer_t *rb, uint8_t *data, uint16_t len)
{
    uint16_t i;
    for (i = 0; i < len; i++) {
        if (rb->tail == rb->head) {
            // 缓冲区为空
            break;
        }
        data[i] = rb->buffer[rb->tail];
        rb->tail = (rb->tail + 1) % PRINT_RINGBUF_SIZE;
    }
    return i; // 返回实际读取的字节数
}

// 获取环形缓冲区中可用数据量
uint16_t ringbuf_available(ring_buffer_t *rb)
{
    if (rb->head >= rb->tail) {
        return rb->head - rb->tail;
    } else {
        return PRINT_RINGBUF_SIZE - rb->tail + rb->head;
    }
}

// 获取环形缓冲区中空闲空间
uint16_t ringbuf_free(ring_buffer_t *rb)
{
    return PRINT_RINGBUF_SIZE - ringbuf_available(rb) - 1;
}