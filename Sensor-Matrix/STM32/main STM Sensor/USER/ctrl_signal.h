#ifndef __CTRL_SIGNAL_H__
#define __CTRL_SIGNAL_H__

#include <stdint.h>

// 控制信号数据结构（64字节）
typedef struct {
    uint8_t main_id;           // 上位机ID (0-255)
    uint8_t target_id;         // 目标ID (0-255)
    uint8_t start_stop;         // 启停信号: 0=待机, 1=活跃
    uint8_t pause_resume;       // 暂停信号: 0=恢复, 1=暂停
    uint8_t checksum;           // 校验和: 前63字节累加和低8位
    uint8_t reserved[59];       // 预留字段，填充0
} CtrlSignalTypedef;


uint8_t calc_checksum(const uint8_t *data, uint16_t len);
uint8_t send_ack(uint8_t *ack_data);

#endif /* __CTRL_SIGNAL_H__ */