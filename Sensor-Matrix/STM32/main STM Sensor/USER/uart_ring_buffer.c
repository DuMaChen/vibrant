#include "uart_ring_buffer.h"
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

// 初始化发送缓冲区
void UART_TxRingBuffer_Init(UART_TxRingBuffer *tx_buf, UART_HandleTypeDef *huart) {
    memset(tx_buf->buffer, 0, UART_TX_BUFFER_SIZE);
    tx_buf->head = 0;
    tx_buf->tail = 0;
    tx_buf->is_sending = false;
    tx_buf->huart = huart;
}

// 初始化接收缓冲区
void UART_RxRingBuffer_Init(UART_RxRingBuffer *rx_buf, UART_HandleTypeDef *huart) {
    memset(rx_buf->buffer, 0, UART_RX_BUFFER_SIZE);
    rx_buf->head = 0;
    rx_buf->tail = 0;
    rx_buf->huart = huart;
    
    // 启动中断接收
    HAL_UART_Receive_IT(huart, &rx_buf->buffer[rx_buf->head], 1);
}

// 计算缓冲区空闲空间
static uint16_t UART_TxRingBuffer_FreeSpace(UART_TxRingBuffer *tx_buf) {
    if (tx_buf->tail > tx_buf->head) {
        return tx_buf->tail - tx_buf->head - 1;
    } else {
        return (UART_TX_BUFFER_SIZE - (tx_buf->head - tx_buf->tail) - 1);
    }
}

// 写入数据到发送缓冲区
bool UART_TxRingBuffer_Write(UART_TxRingBuffer *tx_buf, const uint8_t *data, uint16_t len) {
    // 检查是否有足够空间
    if (len > UART_TxRingBuffer_FreeSpace(tx_buf)) {
        return false; // 缓冲区空间不足
    }
    
    // 关闭中断，确保操作原子性
    __disable_irq();
    
    // 写入数据
    for (uint16_t i = 0; i < len; i++) {
        tx_buf->buffer[tx_buf->head] = data[i];
        tx_buf->head = (tx_buf->head + 1) % UART_TX_BUFFER_SIZE;
    }
    
    __enable_irq();
    
    // 如果不在发送中，则启动发送
    if (!tx_buf->is_sending) {
        UART_TxRingBuffer_StartTransmit(tx_buf);
    }
    
    return true;
}

// 开始发送数据
void UART_TxRingBuffer_StartTransmit(UART_TxRingBuffer *tx_buf) {
    if (tx_buf->head == tx_buf->tail) {
        tx_buf->is_sending = false;
        return; // 缓冲区为空，无需发送
    }
    
    tx_buf->is_sending = true;
    
    // 计算要发送的数据长度
    uint16_t len = (tx_buf->head > tx_buf->tail) ? 
                  (tx_buf->head - tx_buf->tail) : 
                  (UART_TX_BUFFER_SIZE - tx_buf->tail);
    
    // 限制单次发送长度，避免过长时间占用中断
    if (len > 32) {
        len = 32;
    }
    
    // 启动中断发送
    HAL_UART_Transmit_IT(tx_buf->huart, &tx_buf->buffer[tx_buf->tail], len);
}

// 处理发送完成中断
void UART_TxRingBuffer_IRQHandler(UART_TxRingBuffer *tx_buf) {
    // 更新尾指针
    uint16_t sent_len = tx_buf->huart->TxXferCount;
    tx_buf->tail = (tx_buf->tail + (tx_buf->huart->TxXferSize - sent_len)) % UART_TX_BUFFER_SIZE;
    
    // 检查是否还有数据要发送
    if (tx_buf->head != tx_buf->tail) {
        UART_TxRingBuffer_StartTransmit(tx_buf);
    } else {
        tx_buf->is_sending = false;
    }
}

// 处理接收中断
void UART_RxRingBuffer_IRQHandler(UART_RxRingBuffer *rx_buf) {
    // 更新头指针
    rx_buf->head = (rx_buf->head + 1) % UART_RX_BUFFER_SIZE;
    
    // 检查是否有溢出
    if (rx_buf->head == rx_buf->tail) {
        // 发生溢出，移动尾指针
        rx_buf->tail = (rx_buf->tail + 1) % UART_RX_BUFFER_SIZE;
    }
    
    // 继续接收下一个字节
    HAL_UART_Receive_IT(rx_buf->huart, &rx_buf->buffer[rx_buf->head], 1);
}

// 获取接收缓冲区可用数据长度
uint16_t UART_RxRingBuffer_Available(UART_RxRingBuffer *rx_buf) {
    return (rx_buf->head >= rx_buf->tail) ? 
           (rx_buf->head - rx_buf->tail) : 
           (UART_RX_BUFFER_SIZE - rx_buf->tail + rx_buf->head);
}

// 从接收缓冲区读取数据
uint16_t UART_RxRingBuffer_Read(UART_RxRingBuffer *rx_buf, uint8_t *data, uint16_t max_len) {
    if (max_len == 0 || data == NULL) {
        return 0;
    }
    
    uint16_t available = UART_RxRingBuffer_Available(rx_buf);
    uint16_t read_len = (available < max_len) ? available : max_len;
    
    if (read_len == 0) {
        return 0;
    }
    
    __disable_irq();
    
    for (uint16_t i = 0; i < read_len; i++) {
        data[i] = rx_buf->buffer[rx_buf->tail];
        rx_buf->tail = (rx_buf->tail + 1) % UART_RX_BUFFER_SIZE;
    }
    
    __enable_irq();
    
    return read_len;
}

// 格式化打印函数
int UART_Printf(UART_TxRingBuffer *tx_buf, const char *format, ...) {
    char temp_buf[128];
    va_list args;
    
    va_start(args, format);
    int len = vsnprintf(temp_buf, sizeof(temp_buf), format, args);
    va_end(args);
    
    if (len <= 0 || len >= sizeof(temp_buf)) {
        return -1; // 格式化失败或缓冲区不足
    }
    
    if (!UART_TxRingBuffer_Write(tx_buf, (uint8_t*)temp_buf, len)) {
        return -2; // 发送缓冲区满
    }
    
    return len;
}
