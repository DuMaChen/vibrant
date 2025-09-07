#include "ctrl_signal.h"

// 校验和计算函数
uint8_t calc_checksum(const uint8_t *data, uint16_t len) {
    uint16_t sum = 0;
    for (uint16_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint8_t)(sum & 0xFF);
}

uint8_t send_ack(uint8_t *ack_data)
{
    //TODO: 发送ack数据
    return 0;
}