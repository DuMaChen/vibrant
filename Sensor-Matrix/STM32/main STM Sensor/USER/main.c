/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller

        Version 2.2.1, 260422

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
#include "node_id.h"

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
volatile uint8_t rx_queue_full_flag = 0; // RX队列满标志（用于中断中标记）

// TDMA 控制变量
extern uint32_t tdma_slot_us;   // 每个节点分配到的时隙宽度 (例如：800us)
extern uint32_t tdma_frame_us;  // 整个系统一帧的总时间 (例如：10000us，即100Hz)
extern uint32_t my_hash;

uint32_t next_tdma_tx_time = 0; // 下次该我发射的绝对微秒时间点

// uint8_t local_unicast_addr[5] = {0x00, 0x00, 0x00, 0x00, 0x00}; // 本机单播地址

uint8_t allocated_device_id = 0x00;

inv_imu_device_t icm45686_dev;

Payload_IMU_t imu_data;
RF_Packet_t last_rx_rf_packet;

rx_queue_t rx_queue;
tx_queue_t tx_queue;      // 发送缓冲队列（IMU数据包），用于错误重传
tx_queue_t tx_ctrl_queue; // 发送缓冲队列（控制信号）

// 状态变量
volatile DeviceState dev_state = DEV_STATE_NOT_INITIALIZED;

void rx_queue_init(rx_queue_t *q);

void IMU_DataPkt_Fill(Payload_IMU_t *imu_data);
uint8_t send_imu_data(void);

int main(void) {
  // 初始化系统时钟
  SystemInit();

  // 初始化延时函数
  delay_init();
  Initial_Timer3();
	node_id_init();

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
	
	initialize();

  printf("Sensor initialized. Waiting for activate.\r\n");

  uint32_t last_beacon_rx_time = get_global_micros();

  while (1) {
    // 1. 处理接收队列中的命令与信标 (队列机制天然保护了中断)
    if (rx_queue_full_flag) {
      // printf("RX Q full! Dropped.\r\n");
      rx_queue_full_flag = 0;
    }

    static uint8_t packet[PAYLOAD_SIZE];
    while (rx_queue_get(&rx_queue, packet)) {
      
      // 更新信标收到时间，用于断连超时检测
			last_beacon_rx_time = get_local_micros();
      
      // 解析命令。由于不在中断内执行，如果这里是 ALOHA 寻呼，
      // 内部调用的 delay_ms(hash_delay) 退避是绝对安全的，不会阻塞 EXTI0 继续接收信号！
      analyze_control_signal(packet, PAYLOAD_SIZE);
    }

		// 2. 校准状态：驱动 IMU + 状态机
    if (dev_state == DEV_STATE_CALIBRATING && allocated_device_id != 0) {
        // 必须先调用 GetAHRSFeatures 让 Mahony 迭代，
        // CalibTick 读到的才是本帧最新四元数。
        // 校准期间不发送普通数据包（丢弃输出）。
        int16_t q_dummy[4], la_dummy[3], ra_dummy[3], rg_dummy[3];
        ICM45686_GetAHRSFeatures(q_dummy, la_dummy, ra_dummy, rg_dummy);

        // 驱动校准状态机
        ICM45686_CalibTick();

        // 校准失败：通知上位机
        if (ICM45686_CalibIsFailed()) {
            send_calibration_frame(0 /* failed */);
            ICM45686_CalibReset();
            dev_state = DEV_STATE_READY_FOR_RECORDING;
        }
        // 校准成功：发送参考帧
        else if (ICM45686_CalibIsDone()) {
            send_calibration_frame(1 /* success */);
            ICM45686_CalibReset();
					  dev_state = DEV_STATE_READY_FOR_RECORDING;
        }
    }
		// 3. TDMA 严格时隙发射逻辑 (IMU数据)
    if ((dev_state == DEV_STATE_RECORDING || dev_state == DEV_STATE_READY_FOR_RECORDING)
			&& allocated_device_id != 0) {
			uint32_t current_local = get_local_micros(); 
      
			if ((int32_t)(current_local - next_tdma_tx_time) >= 0) {
					// 防止因长时间挂起后的爆发式追赶
					// 若已落后超过 1 个帧，直接跳到下一个合理时间点
					int32_t lag = (int32_t)(current_local - next_tdma_tx_time);
					if (lag > (int32_t)tdma_slot_us) {
							// 落后过多，跳帧对齐
							uint32_t skip = (uint32_t)(lag / tdma_slot_us);
							next_tdma_tx_time += tdma_slot_us * (skip + 1);
							// 可选：printf("TDMA skip %u frames\r\n", skip);
					} else {
						  IMU_DataPkt_Fill(&imu_data);
						  if(dev_state == DEV_STATE_RECORDING)
							{
								send_imu_data();
							}
							next_tdma_tx_time += tdma_slot_us;
					}
			}
    }

    // 4. 脱网超时保护 (取代旧的 keepalive 机制)
    if (dev_state != DEV_STATE_IDLE && allocated_device_id != 0) {
       // 如果超过 2 秒 (2,000,000 微秒) 没有收到任何 ESP32 信标
			 if ((int32_t)(get_local_micros() - last_beacon_rx_time) > 2000000) {
           printf("Connection Lost! Back to IDLE.\r\n");
           dev_state = DEV_STATE_IDLE;
           // allocated_device_id = 0; // 丢弃 ID，准备重新接受 ALOHA 寻呼
				   ICM45686_EnterLowPower();
       }
    }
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
  // 1. 填充包的序列号
  imu_data.seq_num = current_seq++;

  // 2. 将全局绝对偏移时间填入（可选，方便上位机对齐）
  imu_data.local_time_delta = get_global_micros() & 0xFFFF;
	
	RF_Packet_t packet;
	packet.header.node_id = allocated_device_id;
	packet.payload.imu = imu_data;
	packet.header.packet_type = PACKET_TYPE_DATA;

  // 3. 发送
  SI24R1_TX_Mode();
  SI24R1_TxPacket((uint8_t *)&packet);
  SI24R1_RX_Mode();
  
  return 1; // 始终返回成功，由上位机根据 seq 序号来判断掉帧率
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

void IMU_DataPkt_Fill(Payload_IMU_t *imu_data) {
  float accel[3], gyro[3];
  float temp_deg;
  int raw_data_unavailable = ICM45686_GetRawData(accel, gyro, &temp_deg);
  if (!raw_data_unavailable) {
    imu_data->local_time_delta = get_global_micros() & 0xFFFF;

		// GetAHRSFeatures内部自行读取传感器，并写入所有四个输出字段
		ICM45686_GetAHRSFeatures(
				imu_data->quat, 
				imu_data->linear_acc, 
				imu_data->accel, 
				imu_data->gyro
		);
	}
}

void send_calibration_frame(uint8_t success)
{
    RF_Packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));

    pkt.header.packet_type = PACKET_TYPE_CALIBRATE_SAMPLE;
    pkt.header.node_id = allocated_device_id;

    Payload_IMU_t *imu = &pkt.payload.imu;

    imu->seq_num = success ? 0x4000U : 0x0000U;

    if (success) {
        const ICM_CalibResult_t *ref = ICM45686_CalibGetRef();
        // 直接使用 q_i16[]，编码方式与正常数据帧完全一致：
        // q_i16[i] = clamp(q[i] * 32768, -32767, 32767)
        // 上位机无需区分解码方式
        imu->quat[0] = ref->q_i16[0]; /* w */
        imu->quat[1] = ref->q_i16[1]; /* x */
        imu->quat[2] = ref->q_i16[2]; /* y */
        imu->quat[3] = ref->q_i16[3]; /* z */
    }
    // 失败帧：quat 已由 memset 置零，无需额外操作

    // 时间戳：供上位机做延迟估计
    imu->local_time_delta = get_global_micros() & 0xFFFF;
		
		uint32_t delay_slot = (my_hash % 20) * 10; 
		delay_ms(delay_slot);

    send_response(&pkt, "CalSample", pkt.header.packet_type);
}
