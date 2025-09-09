#include "ctrl_signal.h"
#include "main.h"
#include "delay.h"
#include "Si24R1.h"
#include "usart.h"

#include <string.h>

extern uint32_t packet_count;

// 校验和计算函数
uint8_t calc_checksum(const uint8_t *data, uint16_t len) {
    uint16_t sum = 0;
    for (uint16_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint8_t)(sum & 0xFF);
}

// 对主机发来的SYN发送ACK
uint8_t send_ack(uint32_t *last_seq_num)
{
    // 准备ack数据
    CtrlSignalTypedef ctrl_signal;
    ctrl_signal.main_id = SENSOR_ID;
    ctrl_signal.target_id = TARGET_BROADCAST; // 广播
    ctrl_signal.control_signal = 0x00; // 无控制信号
    ctrl_signal.comm_flag = COMM_FLAG_ACK | COMM_FLAG_SYN; // 确认标志位: ACK + SYN
    ctrl_signal.timestamp = nowtime;
    ctrl_signal.sequence_num = (*last_seq_num) + 1; // 序列号+1
    (*last_seq_num) = ctrl_signal.sequence_num; // 更新序列号
    // 发送数据
    return send_ctrl_signal(&ctrl_signal, "ACK for SYN");
}

// 发送控制信号
// extra_info: 附加信息, 并不会实际发送
uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info)
{
  ctrl_signal->hdr_len = sizeof(CtrlSignalTypedef) - RESERVED_SIZE; // 头部长度
  // 填充预留区
  for (uint8_t i = 0; i < RESERVED_SIZE; i++)
    ctrl_signal->reserved[i] = 0x00;

  // 计算校验和
  ctrl_signal->checksum =
      calc_checksum((uint8_t *)ctrl_signal, sizeof(CtrlSignalTypedef) - 1); // 校验和


  uint8_t status;
  uint32_t tx_timeout = 0;

  // 切换到发送模式
  SI24R1_TX_Mode();
  // 发送数据包
  SI24R1_TxPacket((uint8_t *)(&ctrl_signal));
  delay_us(50);

  while (1) {
    status = SI24R1_Read_Reg(STATUS);
    if ((status & TX_DS) || (status & MAX_RT))
      break;
    if (tx_timeout++ > 10000) {
      printf("TX timeout!\r\n");
      // 超时后强制复位FIFO和状态
      SI24R1_Write_Reg(FLUSH_TX, NOP);
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
      break;
    }
    delay_us(10); // 延长单次等待，减少CPU占用
  }

    SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
    delay_us(20); // 等待寄存器写入生效

    // 验证FIFO是否清空
    uint8_t fifo_status = SI24R1_Read_Reg(FIFO_STATUS);
    if (!(fifo_status & TX_EMPTY)) {
      SI24R1_Write_Reg(FLUSH_TX, NOP); // 再次清理FIFO
      delay_us(10);
    }

    // 打印发送结果
    if (status & TX_DS) {
      printf("Sent [%u] (ACK) : %s | STATUS: 0x%X\r\n", packet_count++, extra_info, status);
    } else if (status & MAX_RT) {
      printf("Sent [%u] (MAX RT) : %s| STATUS: 0x%X\r\n", packet_count++, extra_info,
      status);
    } else {
      printf("Sent [%u] (timeout) : %s| STATUS: 0x%X\r\n", packet_count++, extra_info,
             status);
    }

    SI24R1_RX_Mode();
		return 0;
}

uint8_t analyze_control_signal(const uint8_t *data, uint16_t len)
{
    if (len < PAYLOAD_SIZE) {
        printf("Invalid control signal length: %d\r\n", len);
        return 0;
    }

    CtrlSignalTypedef ctrl_signal;
    memcpy(&ctrl_signal, data, sizeof(CtrlSignalTypedef));

    // 校验和验证
    if (calc_checksum((uint8_t *)&ctrl_signal, sizeof(ctrl_signal) - 1) != ctrl_signal.checksum) {
        printf("Invalid checksum: 0x%X\r\n", ctrl_signal.checksum);
        return 0;
    }

    // 解析控制信号
    // 情况0： 目标ID不匹配，且不是广播
    if (ctrl_signal.target_id != SENSOR_ID && ctrl_signal.target_id != TARGET_BROADCAST) {
        printf("Control signal not for this sensor (target_id: 0x%X)\r\n", ctrl_signal.target_id);
        return 0;
    }

    // 情况1： 确认标志位: SYN => 来自主机的第一次握手
    if (ctrl_signal.comm_flag & COMM_FLAG_SYN) {
        printf("SYN received\r\n");
        last_sequence_num = ctrl_signal.sequence_num;
        // 发送ACK
        send_ack(&last_sequence_num);

        // TODO: 得到初始化信号，启动
    }
		return 0;
}