/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller

        Version 1.2.2, 260227

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "main.h"
#include "delay.h"
#include "spi.h"
#include "usart.h"

#include "ICM45686.h"
#include "Si24R1.h"
#include "ctrl_signal.h"
#include "icm45686_typedef.h"

#include "stm32f10x.h"
#include "stm32f10x_exti.h"

#include "stdio.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "inv_imu.h"
#include "inv_imu_driver.h"

#include "inv_imu.h"
#include "inv_imu_driver.h"

extern uint32_t main_timestamp;
extern uint8_t handshaking;
uint32_t keepalive_timestamp = UINT32_MAX;

uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t received_count = 0;

uint8_t device_active = 0; // 0=待机, 1=活跃
volatile uint32_t current_seq = 0;
volatile uint32_t acknowledged_seq = 1;
volatile uint32_t last_received_seq = 0;         // 最后成功接收的包序列号
volatile uint32_t nak_waiting_for_seq = 0;       // 正在等待重传的序列号
volatile NakStatus nak_status = NAK_STATUS_IDLE; // NAK状态
volatile uint8_t rx_queue_full_flag = 0; // RX队列满标志（用于中断中标记）

uint8_t local_unicast_addr[5] = {0x00, 0x00, 0x00, 0x00, 0x00}; // 本机单播地址

uint8_t allocated_device_id = 0x00;

inv_imu_device_t icm45686_dev;

volatile float ypr[3]; // 姿态角数据
IMU45686_DataTypedef imu_data;

rx_queue_t rx_queue;
tx_queue_t tx_queue;      // 发送缓冲队列（IMU数据包），用于错误重传
tx_queue_t tx_ctrl_queue; // 发送缓冲队列（控制信号）

// 状态变量
volatile DeviceState dev_state = DEV_STATE_NOT_INITIALIZED;
uint32_t confirm_timeout = 0; // 等待确认超时计数器
uint32_t handshake_seq = 0;   // 保存第二次握手包的序列号，用于超时重传
uint8_t nak_retry_count = 5;

void rx_queue_init(rx_queue_t *q);

void IMU_DataPkt_Fill(IMU45686_DataTypedef *imu_data);
uint8_t send_imu_data(void);

int main(void) {
  // 初始化系统时钟
  SystemInit();

  // 初始化延时函数
  delay_init();
  Initial_Timer3();

  // 初始化串口
  USART1_Init(115200);
  rx_queue_init(&rx_queue);
  tx_queue_init(&tx_queue);      // 初始化发送缓冲队列
  tx_queue_init(&tx_ctrl_queue); // 初始化发送缓冲队列

  // 初始化GPIO，用于Si24R1
  GPIO_Configuration();

  // 初始化SPI1, 用于Si24R1
  SPI1_Init();

  printf("P.VibrantMotion, STM32F103C8T6 Unit, Ver %02X\r\n", VERSION_TYPE);

  // 检测Si24R1是否存在
  if (SI24R1_Check()) {
    printf("Si24R1 not detected! Check wiring.\r\n");
    while (1)
      ;
  }

  // 初始化Si24R1并进入接收模式
  SI24R1_Config();
  SI24R1_RX_Mode();

  printf("Sensor initialized. Waiting for activate.\r\n");

  while (1) {
    uint32_t last_timestamp = nowtime;

    // 检查RX队列是否满（在中断中设置的标志）
    if (rx_queue_full_flag) {
      printf("RX queue full! Packet dropped.\r\n");
      rx_queue_full_flag = 0;
    }

    static uint8_t packet[PAYLOAD_SIZE];
    while (rx_queue_get(&rx_queue, packet)) {
      // 解析控制信号
      //      			 printf("Recv:");
      //      		   uint8_t *ctrl_signal_ptr = (uint8_t *)&packet;
      //      		   for (int i = 0; i < PAYLOAD_SIZE; i++) {
      //      			   printf("%02X ", ctrl_signal_ptr[i]);
      //      		  }
      //						 printf("\r\n");
      analyze_control_signal(packet, PAYLOAD_SIZE);
    }

    if (dev_state == DEV_STATE_WAIT_CONFIRM || dev_state == DEV_STATE_ARMED) {
//      uint32_t elapsed;
//      if (last_timestamp >= confirm_timeout) {
//        elapsed = last_timestamp - confirm_timeout;
//      } else {
//        // 时间戳回绕，计算回绕后的时间差
//        elapsed = (UINT32_MAX - confirm_timeout) + last_timestamp + 1;
//      }

//      if (elapsed > 360000) {
//        if (nak_retry_count <= 0) {
//          printf("Max retries reached! Back to Idle\r\n");
//          dev_state = DEV_STATE_IDLE;
//        }
//        printf("Wait confirm timeout! Sending NAK request\r\n");
//        // 请求重传期望收到的包
//        uint32_t seq_to_request;
//        if (nak_waiting_for_seq != 0) {
//          seq_to_request = nak_waiting_for_seq; // 继续请求同一个
//        } else {
//          seq_to_request = last_received_seq + 1; // 第一次请求
//          nak_waiting_for_seq = seq_to_request;
//          nak_status = NAK_STATUS_WAITING;
//        }
//        nak_retransmit_request(last_received_seq + 1);
//        confirm_timeout = last_timestamp;

//        if (nak_waiting_for_seq != 0 &&
//            last_received_seq >= nak_waiting_for_seq) {
//          nak_waiting_for_seq = 0;
//          nak_status = NAK_STATUS_SUCCESS;
//          nak_retry_count = NAK_MAX_RETRY_COUNT; // 重置重试计数
//        }
//      }
    }
    // 处理初始化握手超时（第二次握手后等待第三次握手）
//    else if (dev_state == DEV_STATE_HANDSHAKE) {
//      uint32_t elapsed;
//      if (last_timestamp >= confirm_timeout) {
//        elapsed = last_timestamp - confirm_timeout;
//      } else {
//        // 时间戳回绕，计算回绕后的时间差
//        elapsed = (UINT32_MAX - confirm_timeout) + last_timestamp + 1;
//      }

//      if (elapsed > 120000) {
//        if (nak_retry_count <= 0) {
//          printf("Handshake max retries reached! Reset to NOT_INITIALIZED\r\n");
//          dev_state = DEV_STATE_NOT_INITIALIZED;
//          handshaking = 0;
//          nak_retry_count = NAK_MAX_RETRY_COUNT;
//        } else {
//          printf(
//              "Handshake timeout! Retransmitting 2nd handshake (seq: %u)\r\n",
//              handshake_seq);
//          nak_retransmit_response(handshake_seq);
//					NVIC_DisableIRQ(EXTI0_IRQn);
//          confirm_timeout = last_timestamp;
//					NVIC_EnableIRQ(EXTI0_IRQn);
//        }
//      }
//    }

    if (dev_state == DEV_STATE_IDLE) {
      // 空闲状态下，每隔30s发送保活包
      uint32_t elapsed;
      if (last_timestamp >= keepalive_timestamp) {
        elapsed = last_timestamp - keepalive_timestamp;
      } else {
        // 时间戳回绕，计算回绕后的时间差
        elapsed = (UINT32_MAX - keepalive_timestamp) + last_timestamp + 1;
      }

      if (elapsed > 300000) {
        printf("Sending Keep-alive signal\r\n");
        send_keepalive();
        keepalive_timestamp = last_timestamp;
      }
    }
    // 仅在录制中发送数据包
    if (dev_state == DEV_STATE_RECORDING) {
      // 读取ICM45686数据
      IMU_DataPkt_Fill(&imu_data);
      // 每1s发送一次数据包
      if (last_timestamp - last_tx_time > 4000) {
        // printf("IMU pkg To be sent: ");
        // uint8_t *ctrl_signal_ptr = (uint8_t *)&imu_data;
        // for (int i = 0; i < PAYLOAD_SIZE; i++) {
        //   printf("%02X ", ctrl_signal_ptr[i]);
        // }
        send_imu_data();
        last_tx_time = last_timestamp;
      }
    }

    // CPU空闲，降低功耗
    delay_ms(1);
  }
}

uint8_t initialize(void) {
  if (ICM45686_Init(1, 1, 1) != ICM45686_OK) {
    printf("ICM45686 initialization failed. Check wiring!\r\n");
    return -1;
  }
  return 1;
}

uint8_t send_imu_data(void) {
  uint8_t status;
  uint32_t tx_timeout = 0;
  imu_data.pkt_seq = current_seq;

  // 发送前禁用中断，避免SPI冲突
  NVIC_DisableIRQ(EXTI0_IRQn);

  // 切换到发送模式
  SI24R1_TX_Mode();
  // 发送数据包
  SI24R1_TxPacket((uint8_t *)(&imu_data));
  delay_us(50);

  while (1) {
    status = SI24R1_Read_Reg(STATUS);
    if ((status & TX_DS) || (status & MAX_RT))
      break;
    if (tx_timeout++ > 1000) {
      printf("TX timeout!\r\n");
      // 超时后强制复位FIFO和状态
      SI24R1_Write_Reg(FLUSH_TX, NOP);
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
      return 0; // 发送失败
    }
    delay_us(10); // 延长单次等待，减少CPU占用
  }

  if (status & TX_DS) {
    // 发送成功，将数据包加入发送缓冲队列
    if (!tx_queue_put(&tx_queue, (uint8_t *)&imu_data, imu_data.pkt_seq,
                      nowtime)) {
      printf("TX queue full! Oldest packet removed.\r\n");
    }
  } else if (status & MAX_RT) {
    // 达到最大重传次数，仍然缓存数据包
    if (!tx_queue_put(&tx_queue, (uint8_t *)&imu_data, imu_data.pkt_seq,
                      nowtime)) {
      printf("TX queue full! Oldest packet removed.\r\n");
    }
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
    printf("#%02X Sent [%u] (ACK)\r\n", allocated_device_id, imu_data.pkt_seq);
  } else if (status & MAX_RT) {
    printf("#%02X Sent [%u] (MAX RT)\r\n", allocated_device_id,
           imu_data.pkt_seq);
  } else {
    printf("#%02X Sent [%u] (timeout)\r\n", allocated_device_id,
           imu_data.pkt_seq);
  }

  current_seq++;
  acknowledged_seq++;

  // 切换到接收模式
  SI24R1_RX_Mode();
  // 发送完成后重新使能中断
  NVIC_EnableIRQ(EXTI0_IRQn);
  return 1; // 发送成功
}

// ==================== 发送缓冲队列操作函数 ====================

// 初始化发送缓冲队列
void tx_queue_init(tx_queue_t *q) {
  q->head = 0;
  q->tail = 0;
  q->count = 0;
}

// 向发送缓冲队列添加数据包
// 参数: q - 队列指针, data - 数据包(32字节), seq_num - 序列号, timestamp -
// 时间戳 返回: 1-成功, 0-队列已满（会自动移除最旧的数据包）
uint8_t tx_queue_put(tx_queue_t *q, const uint8_t *data, uint32_t seq_num,
                     uint32_t timestamp) {
  uint16_t next_head = (q->head + 1) % TX_QUEUE_SIZE;

  // 如果队列已满，移除最旧的数据包
  if (next_head == q->tail) {
    tx_queue_remove_oldest(q);
    next_head = (q->head + 1) % TX_QUEUE_SIZE;
  }

  memcpy(q->data[q->head], data, PAYLOAD_SIZE);
  q->seq_num[q->head] = seq_num;
  q->timestamp[q->head] = timestamp;
  q->head = next_head;
  q->count++;

  return 1; // 成功添加
}

// 从发送缓冲队列获取最旧的数据包（FIFO顺序）
// 参数: q - 队列指针, data - 输出数据包缓冲区, seq_num - 输出序列号, timestamp
// - 输出时间戳 返回: 1-成功, 0-队列为空
uint8_t tx_queue_get(tx_queue_t *q, uint8_t *data, uint32_t *seq_num,
                     uint32_t *timestamp) {
  if (q->tail == q->head) {
    return 0; // 队列为空
  }

  memcpy(data, q->data[q->tail], PAYLOAD_SIZE);
  if (seq_num != NULL) {
    *seq_num = q->seq_num[q->tail];
  }
  if (timestamp != NULL) {
    *timestamp = q->timestamp[q->tail];
  }
  q->tail = (q->tail + 1) % TX_QUEUE_SIZE;
  q->count--;

  return 1; // 成功获取
}

// 根据序列号从发送缓冲队列获取数据包（用于错误重传）
// 参数: q - 队列指针, seq_num - 要查找的序列号, data - 输出数据包缓冲区
// 返回: 1-找到并复制成功, 0-未找到
uint8_t tx_queue_get_by_seq(tx_queue_t *q, uint32_t seq_num, uint8_t *data) {
  uint16_t idx = q->tail;

  while (idx != q->head) {
    if (q->seq_num[idx] == seq_num) {
      memcpy(data, q->data[idx], PAYLOAD_SIZE);
      return 1; // 找到并复制成功
    }
    idx = (idx + 1) % TX_QUEUE_SIZE;
  }

  return 0; // 未找到
}

// 移除发送缓冲队列中最旧的数据包
// 返回: 1-成功移除, 0-队列为空
uint8_t tx_queue_remove_oldest(tx_queue_t *q) {
  if (q->tail == q->head) {
    return 0; // 队列为空
  }

  q->tail = (q->tail + 1) % TX_QUEUE_SIZE;
  if (q->count > 0) {
    q->count--;
  }

  return 1; // 成功移除
}

// 获取发送缓冲队列中的数据包数量
uint16_t tx_queue_count(tx_queue_t *q) { return q->count; }

// 清空发送缓冲队列
void tx_queue_clear(tx_queue_t *q) {
  q->head = 0;
  q->tail = 0;
  q->count = 0;
}

// 初始化接收队列
void rx_queue_init(rx_queue_t *q) {
  q->head = 0;
  q->tail = 0;
}

// 向接收队列添加数据包
uint8_t rx_queue_put(rx_queue_t *q, const uint8_t *data) {
  uint16_t next_head = (q->head + 1) % RX_QUEUE_SIZE;
  if (next_head == q->tail) {
    return 0; // 队列已满
  }

  memcpy(q->data[q->head], data, PAYLOAD_SIZE);
  q->head = next_head;
  return 1; // 成功添加
}

// 从接收队列获取数据包
uint8_t rx_queue_get(rx_queue_t *q, uint8_t *data) {
  if (q->tail == q->head) {
    return 0; // 队列为空
  }

  memcpy(data, q->data[q->tail], PAYLOAD_SIZE);
  q->tail = (q->tail + 1) % RX_QUEUE_SIZE;
  return 1; // 成功获取
}

void EXTI0_IRQHandler(void) {
  if (EXTI_GetITStatus(EXTI_Line0) != RESET) {
    // 读取Si24R1接收数据
    uint8_t status = SI24R1_Read_Reg(STATUS);

    if (status & RX_DR) {
      // 读取接收数据
      SI24R1_Read_Buf(R_RX_PAYLOAD, rx_buffer, PAYLOAD_SIZE);
      // 将数据包添加到接收队列
      if (rx_queue_put(&rx_queue, rx_buffer)) {
        received_count++;
      } else {
        // 队列已满，丢弃数据包（设置标志，不在中断中printf）
        rx_queue_full_flag = 1;
      }
    }

    // 清除RX_DR标志并清理接收FIFO
    SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);
    GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
    SPIx_ReadWriteByte(FLUSH_RX);
    GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);

    // 清除中断标志位
    EXTI_ClearITPendingBit(EXTI_Line0);
  }
}

void IMU_DataPkt_Fill(IMU45686_DataTypedef *imu_data) {
  // 1. 初始化data_flag：高4位固定为0xF0（结构标识），低3位初始为0
  imu_data->data_flag = 0xF0;

  // 2. 读取传感器原始数据并判断有效性
  float accel[3], gyro[3];
  float temp_deg;
  int raw_data_unavailable = ICM45686_GetRawData(accel, gyro, &temp_deg);
  if (!raw_data_unavailable) {
    // 填充原始数据
    imu_data->accel[0] = accel[0];
    imu_data->accel[1] = accel[1];
    imu_data->accel[2] = accel[2];
    imu_data->gyro[0] = (int16_t)(gyro[0] * 1000.0f);
    imu_data->gyro[1] = (int16_t)(gyro[1] * 1000.0f);
    imu_data->gyro[2] = (int16_t)(gyro[2] * 1000.0f);
    // 设置原始数据有效标志（低3位bit0）
    imu_data->data_flag |= 0x01; // 对应ICM_RAW_DATA_VALID（0xF1）
                                 // 3. 解算姿态角并判断有效性
    float ypr[3];
    ICM45686_GetYawPitchRoll(ypr);
    // 填充角度数据
    imu_data->yaw = ypr[0];
    imu_data->pitch = ypr[1];
    imu_data->roll = ypr[2];
    // 设置角度数据有效标志（低3位bit1）
    imu_data->data_flag |= 0x02; // 对应ICM_YAWPITCHROLL_VALID（0xF2）
  }

  // 4. 填充时间戳并设置有效性（默认时间戳有效）
  imu_data->timestamp = nowtime;
  imu_data->data_flag |=
      0x04; // 设置时间戳有效标志（低3位bit2，对应ICM_TIME_VALID（0xF4）

  // 5. 填充传感器ID
  imu_data->sensor_id = allocated_device_id;
}
