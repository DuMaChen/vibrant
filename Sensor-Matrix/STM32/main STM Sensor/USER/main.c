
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
#include "ctrl_signal.h"
#include "icm45686_typedef.h"

#include "stm32f10x.h"
#include "stm32f10x_exti.h"

#include "stdio.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "inv_imu.h"
#include "inv_imu_driver.h"

#include "inv_imu.h"
#include "inv_imu_driver.h"

extern uint32_t main_timestamp;

uint8_t rx_buffer[PAYLOAD_SIZE];
uint32_t last_tx_time = 0;
uint32_t packet_count = 0;
uint32_t received_count = 0;

uint8_t device_active = 0;  // 0=待机, 1=活跃
uint8_t data_recording = 0; // 0=暂停, 1=记录
volatile uint32_t current_seq = 0;

uint8_t allocated_device_id = 0x00;

inv_imu_device_t icm45686_dev;

float ypr[3]; // 姿态角数据
IMU45686_DataTypedef imu_data;

rx_queue_t rx_queue;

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

  // 初始化GPIO，用于Si24R1
  GPIO_Configuration();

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

  printf("STM32 CtrlSignal size: %d, PAYLOAD_SIZE: %d\n",
         sizeof(CtrlSignalTypedef), PAYLOAD_SIZE);

  printf("Sensor initialized. Waiting for control signal...\r\n");

  while (1) {
    // 读取ICM45686数据
    uint32_t last_timestamp = nowtime;

    if (device_active && data_recording) {
      IMU_DataPkt_Fill(&imu_data);
    }
		
		// 录制中：每1s发送一次数据包
    if (device_active && data_recording &&
        last_timestamp - last_tx_time > 10000) {
			printf("IMU pkg To be sent: ");
      uint8_t *ctrl_signal_ptr = (uint8_t *)&imu_data;
      for (int i = 0; i < PAYLOAD_SIZE; i++) {
        printf("%02X ", ctrl_signal_ptr[i]);
      }
      send_imu_data();
      last_tx_time = last_timestamp;
    }


    static uint8_t packet[PAYLOAD_SIZE];
    while (rx_queue_get(&rx_queue, packet)) {
      // 解析控制信号

			analyze_control_signal(packet, PAYLOAD_SIZE);
			printf("Received Ctrl: ");
      uint8_t *ctrl_signal_ptr = (uint8_t *)packet;
      for (int i = 0; i < PAYLOAD_SIZE; i++) {
        printf("%02X ", ctrl_signal_ptr[i]);
      }
    }


    // CPU空闲，降低功耗
    delay_ms(10);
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
	imu_data.pkt_seq = current_seq++;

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
    if (tx_timeout++ > 10000) {
      printf("TX timeout!\r\n");
      // 超时后强制复位FIFO和状态
      SI24R1_Write_Reg(FLUSH_TX, NOP);
      SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
      return 0; // 发送失败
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
    printf("Sent [%u] (ACK) | STATUS: 0x%X\r\n", packet_count++, status);
  } else if (status & MAX_RT) {
    printf("Sent [%u] (MAX RT) | STATUS: 0x%X\r\n", packet_count++, status);
  } else {
    printf("Sent [%u] (timeout) | STATUS: 0x%X\r\n", packet_count++, status);
  }

  // 切换到接收模式
  SI24R1_RX_Mode();
  // 发送完成后重新使能中断
  NVIC_EnableIRQ(EXTI0_IRQn);
  return 1; // 发送成功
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
    // printf("Interrupt triggered! STATUS: 0x%X\r\n", SI24R1_Read_Reg(STATUS));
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
      // 清除RX_DR标志并清理接收FIFO
      SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR);
      GPIO_ResetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
      SPIx_ReadWriteByte(FLUSH_RX);
      GPIO_SetBits(SI24R1_CSN_PORT, SI24R1_CSN_PIN);
    }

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
				// 假设ICM45686_GetYawPitchRoll返回1表示成功，0表示失败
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
    imu_data->data_flag |= 0x04; // 设置时间戳有效标志（低3位bit2，对应ICM_TIME_VALID（0xF4）

    // 5. 填充传感器ID
    imu_data->sensor_id = SENSOR_ID;
}
