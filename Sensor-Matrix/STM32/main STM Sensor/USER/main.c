
/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "main.h"
#include "delay.h"
#include "spi.h"
#include "usart.h"

#include "ICM45686.h"
#include "Si24R1.h"
#include "icm45686_typedef.h"
#include "ctrl_signal.h"

#include "stm32f10x.h"
#include "stm32f10x_exti.h"

#include "stdio.h"
#include <stdint.h>
#include <string.h>

#include "inv_imu.h"
#include "inv_imu_driver.h"

uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t packet_count = 0;
uint32_t received_count = 0;
uint8_t device_active = 0;  // 0=待机, 1=活跃
uint8_t data_recording = 0; // 0=暂停, 1=记录

inv_imu_device_t icm45686_dev;
IMU45686_DataTypedef imu_data;
float ypr[3]; // 姿态角数据

#define RX_QUEUE_SIZE 10 // 接收数据包队列大小

// 接收数据包队列
typedef struct {
  uint8_t data[RX_QUEUE_SIZE][PAYLOAD_SIZE];
  uint16_t head;
  uint16_t tail;
} rx_queue_t;

rx_queue_t rx_queue;

void rx_queue_init(rx_queue_t *q);
uint8_t rx_queue_put(rx_queue_t *q, const uint8_t *data);
uint8_t rx_queue_get(rx_queue_t *q, uint8_t *data);

void IMU_DataPkt_Fill(IMU45686_DataTypedef *imu_data);

#define SENSOR_ID 0x01

int main(void) {
  // 初始化系统时钟
  SystemInit();

  // 初始化延时函数
  Initial_Timer3();

  delay_init();

  // 初始化串口
  USART1_Init(115200);
  rx_queue_init(&rx_queue);

  // 初始化GPIO，用于Si24R1
  GPIO_Configuration();

  if (ICM45686_Init(1, 1, 1) != ICM45686_OK) {
    printf("ICM45686 initialization failed. Check wiring!\r\n");
  }
  // 初始化SPI1, 用于Si24R1
  SPI1_Init();

  // 检测Si24R1是否存在
  if (SI24R1_Check()) {
    printf("Si24R1 not detected! Check wiring.\r\n");
    while (1)
      ;
  }

  // 初始化Si24R1并进入接收模式
  SI24R1_Config();
  SI24R1_RX_Mode();

  printf("Sensor initialized. Waiting for data...\r\n");

  while (1) {
    uint32_t last_timestamp = nowtime;

    IMU_DataPkt_Fill(&imu_data);

    static uint8_t packet[PAYLOAD_SIZE];
    while (rx_queue_get(&rx_queue, packet)) {
      analyze_control_signal(packet, PAYLOAD_SIZE);
      // 格式化并打印接收到的数据
      // printf("Received [%u]: ", received_count);
      // for (int i = 0; i < PAYLOAD_SIZE; i++) {
      //   printf("%02X ", packet[i]);
      // }
      // printf("\r\n");
    }

    // TEMP: 每2秒发送一个数据包
    // if (nowtime - last_tx_time > 2000) {
    //   uint8_t status;
    //   uint32_t tx_timeout = 0;

    //   // 发送前禁用中断，避免SPI冲突
    //   NVIC_DisableIRQ(EXTI0_IRQn);
    //   // 切换到发送模式
    //   SI24R1_TX_Mode();
    //   // 发送数据包
    //   SI24R1_TxPacket((uint8_t *)(&imu_data));
    //   delay_us(50);

    //   while (1) {
    //     status = SI24R1_Read_Reg(STATUS);
    //     if ((status & TX_DS) || (status & MAX_RT))
    //       break;
    //     if (tx_timeout++ > 10000) {
    //       printf("TX timeout!\r\n");
    //       // 超时后强制复位FIFO和状态
    //       SI24R1_Write_Reg(FLUSH_TX, NOP);
    //       SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
    //       break;
    //     }
    //     delay_us(10); // 延长单次等待，减少CPU占用
    //   }

    //   SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
    //   delay_us(20); // 等待寄存器写入生效

    //   // 验证FIFO是否清空
    //   uint8_t fifo_status = SI24R1_Read_Reg(FIFO_STATUS);
    //   if (!(fifo_status & TX_EMPTY)) {
    //     SI24R1_Write_Reg(FLUSH_TX, NOP); // 再次清理FIFO
    //     delay_us(10);
    //   }

    //   // 打印发送结果
    //   if (status & TX_DS) {
    //     printf("Sent [%u] (ACK) | STATUS: 0x%X\r\n", packet_count++, status);
    //   } else if (status & MAX_RT) {
    //     printf("Sent [%u] (MAX RT) | STATUS: 0x%X\r\n", packet_count++, status);
    //   } else {
    //     printf("Sent [%u] (timeout) | STATUS: 0x%X\r\n", packet_count++,
    //            status);
    //   }

    //   SI24R1_RX_Mode();
    //   last_tx_time = nowtime;
    //   NVIC_EnableIRQ(EXTI0_IRQn);
    // }

    // CPU空闲，降低功耗
    delay_ms(10);
  }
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
        // 队列已满，丢弃数据包
        printf("RX queue full! Packet dropped.\r\n");
      }
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);
      SI24R1_Write_Reg(FLUSH_RX, NOP);
    }

    // 清除中断标志位
    EXTI_ClearITPendingBit(EXTI_Line0);
  }
}

void IMU_DataPkt_Fill(IMU45686_DataTypedef *imu_data) {
  // 读取 ICM45686 数据（已转换为物理量）
  float accel[3], gyro[3]; // 存储加速度计 (g) 和陀螺仪 (dps) 数据
  float temp_deg;
  ICM45686_GetRawData(accel, gyro, &temp_deg);
  // 解算姿态角（使用 ICM45686 自带的姿态解算函数）
  float ypr[3]; // yaw/pitch/roll 存储数组
  ICM45686_GetYawPitchRoll(ypr);

  // 填充发送数据结构体
  imu_data->timestamp = nowtime;
  imu_data->accel[0] = accel[0];
  imu_data->accel[1] = accel[1];
  imu_data->accel[2] = accel[2];
  imu_data->gyro[0] = (int16_t)(gyro[0] * 1000.0f);
  imu_data->gyro[1] = (int16_t)(gyro[1] * 1000.0f);
  imu_data->gyro[2] = (int16_t)(gyro[2] * 1000.0f);
  imu_data->yaw = ypr[0];   // 偏航角
  imu_data->pitch = ypr[1]; // 俯仰角
  imu_data->roll = ypr[2];  // 横滚角
  imu_data->sensor_id = SENSOR_ID;
  imu_data->pkt_seq = packet_count;
  imu_data->temp = temp_deg;
}

// 解析控制信号
// 返回值：0: 正常 1: 错误 -1:非本机目标丢弃包
uint8_t analyze_control_signal(uint8_t *rx_buf, uint8_t len) {
  CtrlSignalTypedef *ctrl = (CtrlSignalTypedef *)rx_buf;

  // 校验和验证
  if (ctrl->checksum != calc_checksum(rx_buf, PAYLOAD_SIZE - 1)) {
    printf("Control signal checksum error!\r\n");
    return 0; 
  }
  // 非目标为本机或广播则丢弃包
  if (ctrl->main_id != 0 && ctrl->main_id != 0xFF) {
    return -1;
  }
  device_active = ctrl->start_stop;
  data_recording = (device_active) ? ctrl->pause_resume : 0;

  // 打印状态更新
  printf("ESP32 ID: %d, Active: %d, Recording: %d\r\n", ctrl->main_id,
         device_active, data_recording);

  return 1; // 成功解析控制信号
}
