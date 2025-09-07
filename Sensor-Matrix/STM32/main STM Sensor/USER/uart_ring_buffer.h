#ifndef UART_RING_BUFFER_H
#define UART_RING_BUFFER_H

#include "stm32f1xx_hal.h"
#include <stdint.h>
#include <stdbool.h>

// 缓冲区大小定义，可根据需求调整
#define UART_TX_BUFFER_SIZE 1024
#define UART_RX_BUFFER_SIZE 256

typedef struct {
    uint8_t buffer[UART_TX_BUFFER_SIZE];
    volatile uint16_t head;  // 下一个要写入的位置
    volatile uint16_t tail;  // 下一个要发送的位置
    volatile bool is_sending; // 发送状态标志
    UART_HandleTypeDef *huart; // 关联的UART句柄
} UART_TxRingBuffer;

typedef struct {
    uint8_t buffer[UART_RX_BUFFER_SIZE];
    volatile uint16_t head;  // 下一个要写入的位置
    volatile uint16_t tail;  // 下一个要读取的位置
    UART_HandleTypeDef *huart; // 关联的UART句柄
} UART_RxRingBuffer;

// 初始化函数
void UART_TxRingBuffer_Init(UART_TxRingBuffer *tx_buf, UART_HandleTypeDef *huart);
void UART_RxRingBuffer_Init(UART_RxRingBuffer *rx_buf, UART_HandleTypeDef *huart);

// 发送函数
bool UART_TxRingBuffer_Write(UART_TxRingBuffer *tx_buf, const uint8_t *data, uint16_t len);
void UART_TxRingBuffer_StartTransmit(UART_TxRingBuffer *tx_buf);

// 接收函数
uint16_t UART_RxRingBuffer_Available(UART_RxRingBuffer *rx_buf);
uint16_t UART_RxRingBuffer_Read(UART_RxRingBuffer *rx_buf, uint8_t *data, uint16_t max_len);

// 中断处理函数
void UART_TxRingBuffer_IRQHandler(UART_TxRingBuffer *tx_buf);
void UART_RxRingBuffer_IRQHandler(UART_RxRingBuffer *rx_buf);

// 格式化打印函数
int UART_Printf(UART_TxRingBuffer *tx_buf, const char *format, ...);

#endif // UART_RING_BUFFER_H
