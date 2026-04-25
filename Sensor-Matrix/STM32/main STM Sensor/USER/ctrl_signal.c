/*
	STM32F103C8T6 Sensor Unit for Vibrant Motion Program
	with:
	Si24R1 2.4GHz Wireless Module
	ICM45686 9-Axis IMU Sensor
	STM32F103C8T6 ARM Cortex-M3 Microcontroller

	Version 2.1.1, 260417

	ctrl_signal.c

	Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "ctrl_signal.h"
#include "ICM45686.h"
#include "Si24R1.h"
#include "delay.h"
#include "main.h"
#include "peripheral_ctrl.h"
#include "usart.h"
#include "node_id.h"

#include "stm32f10x_flash.h"

#include <stddef.h> // 需包含此头文件以使用offsetof
#include <stdlib.h>

#include <stdint.h>
#include <string.h>

#define SOFT_UID_FLASH_ADDR 0x0800FC00 

extern uint8_t data_recording;
extern uint8_t device_active;
extern uint8_t allocated_device_id;
extern uint32_t current_seq;
extern uint32_t acknowledged_seq;
extern uint32_t last_received_seq;	 // 最后成功接收的包序列号
extern uint32_t last_tx_time;

extern rx_queue_t rx_queue;
extern tx_queue_t tx_queue;
extern tx_queue_t tx_ctrl_queue;
extern uint8_t local_unicast_addr[5];
extern const uint8_t RX_ADDRESS[5]; // 引用Si24R1中的广播地址

extern DeviceState dev_state;
extern RF_Packet_t last_rx_rf_packet;

volatile uint32_t main_timestamp;
volatile uint8_t emergency_stopped = 0;
volatile uint8_t last_target_id;

volatile uint32_t my_hash = 0;
extern uint32_t time_offset_us;

// TDMA 控制变量
volatile uint32_t tdma_slot_us = TDMA_SLOT * 1000;   // 每个节点分配到的时隙宽度
volatile uint32_t tdma_frame_us = TDMA_SLOT * 100;  // 整个系统一帧的总时间 
extern uint32_t next_tdma_tx_time;
volatile uint32_t align_base_time;


uint32_t get_uid_hash(void) {
// STM32F1 系列的 UID 寄存器地址
uint32_t *uid_base = (uint32_t *)0x1FFFF7E8;

// 将 96 位 ID 的三个 32 位字进行异或，得到唯一哈希
	uint32_t hash = uid_base[0] ^ uid_base[1] ^ uid_base[2];
	
	// 避免哈希值为0（虽然极小概率）
	if (hash == 0) hash = 0x12345678; 
	
	return hash;
}


// 发送回复信号
// extra_info: 附加信息, 并不会实际发送
uint8_t send_response(RF_Packet_t *packet, const char *extra_info, uint8_t packet_type) {
	  SI24R1_TX_Mode();
	  SI24R1_TxPacket((uint8_t *)packet);
	  SI24R1_RX_Mode();

	  printf("#%02X Sent [%u] : %s\r\n",
					 allocated_device_id, current_seq, extra_info);


	return 0;
}

// 收到 ESP32 的 SYNC 信标包时调用此函数
uint8_t time_sync(uint32_t host_timestamp_us) {
		// 偏移量 = 主机绝对时间 - 本地当前绝对时间
		// 这里利用了无符号整数的溢出特性，直接相减即可，不要用除法
		// time_offset_us = host_timestamp_us - get_local_micros();

	  int32_t new_offset = (int32_t)(host_timestamp_us - get_local_micros());
	  // 一阶低通滤波，alpha=0.1，平滑异常跳变
    time_offset_us += (int32_t)((new_offset - (int32_t)time_offset_us) * 0.1f);
		return 1;
}

// 当收到 ESP32 的开始录制 (SYS_RECORDING) 命令时，调用此函数对齐时隙！
void align_tdma_slot(void) {
    // 获取当前全局微秒时间
    // uint32_t current_global = get_global_micros();
    // 计算属于我的第一个发射时间点：
    // 对齐到下一个完整帧起点 + 属于我的时隙偏移 (allocated_device_id 决定了顺序)
    // next_tdma_tx_time = current_global + tdma_frame_us  * allocated_device_id;
	
	  uint32_t current_local = get_local_micros(); // 改用本地时间
	
	  // next_tdma_tx_time = current_local + tdma_frame_us * allocated_device_id;
	  uint32_t slot_boundary = ((current_local / tdma_slot_us) + 1) * tdma_slot_us;
    next_tdma_tx_time = slot_boundary + tdma_slot_us * (uint32_t)allocated_device_id;
	  align_base_time = next_tdma_tx_time;
}


// 控制信号分析函数
void analyze_control_signal(const uint8_t *data, uint16_t len) {
		// 1. 检查包长度 (我们约定始终是 32 字节)
		if (len != CTRL_SIGNAL_LEN) {
				return; 
		}

		// 将裸数据转为联合体
		RF_Packet_t *pkt = (RF_Packet_t *)data;

		// 2. 根据包类型进行状态机分支
		switch (pkt->header.packet_type) {
				// 阶段一：响应设备发现 (类ALOHA 寻呼)
				case PACKET_TYPE_INITIALIZE_DISCOVERY: {
						if (allocated_device_id != 0) break;

						// my_hash = get_uid_hash(); // 只计算一次my_hash
					  my_hash = node_id_get();
						printf("Maincontroller Discovered. Hash: 0x%08X\r\n", my_hash);

						// 构造注册请求包
						RF_Packet_t reg_pkt;
						memset(&reg_pkt, 0, sizeof(RF_Packet_t));
						reg_pkt.header.packet_type = PACKET_TYPE_REQUEST_ID;
						reg_pkt.header.node_id = 0; // 还没分配，填0
						reg_pkt.payload.reg.uid_hash = my_hash;
						reg_pkt.payload.reg.battery_level = 100; // TODO: 填写可能的真实电量

						// 【关键防碰撞机制：哈希退避】
						// 如果 10 个节点同时立刻回复，ESP32 将什么都收不到
						// 取哈希的低位对 20 取模，得到 0~19 的一个数字，每个数字代表 2ms 的延时槽
						// 这样就把节点的回应错开在了 0 ~ 40ms 的时间窗内
						uint32_t delay_slot = (my_hash % 20) * 10; 
						delay_ms(delay_slot);
					
						// 发送请求
						send_response(&reg_pkt, "Requesting ID", PACKET_TYPE_REQUEST_ID);					
						break;
				}

				// 阶段二：解析分配映射表，认领 ID
				case PACKET_TYPE_ASSIGN_ID: {
						// 如果已经有 ID 则不理会
						if (allocated_device_id != 0) break;

						// uint32_t my_hash = get_uid_hash();
						Payload_Assign_t *assign = &pkt->payload.assign;

						// 遍历这页最多 5 个的映射条目
						for (int i = 0; i < assign->count_in_page; i++) {
								if (assign->mapping[i].uid_hash == my_hash) {
										// 找到了我的 Hash！认领 ID
										allocated_device_id = assign->mapping[i].assigned_id;
										
										printf("ID Assigned: %d (Total Nodes: %d)\r\n", 
													 allocated_device_id, assign->total_nodes);
										
										// 状态机跳转：进入 TDMA 待命阶段
									  // initialize();
										dev_state = DEV_STATE_IDLE;
										break;
								}
						}
						break;
				}

				// 阶段三：处理 TDMA 同步与业务控制
				case PACKET_TYPE_CONTROL: {
						// 只有领到 ID 的节点才处理业务信标
						if (allocated_device_id == 0) break;

						Payload_Control_t *sync = &pkt->payload.ctrl;

						// 1. 同步时间基准
						time_sync(sync->global_timestamp);

						// 2. 检查上位机传来的业务状态
						if (sync->current_command == CTRL_SIGNAL_EMERGENCY_STOP) {
								if (dev_state != DEV_STATE_IDLE) {
										// printf("EmerStop Recv\r\n");
										
										// 强制重置设备状态
										dev_state = DEV_STATE_IDLE;
										emergency_stopped = 1;
										emergency_stop(); // 调用紧急停止
										delay_ms(3);
										// 执行硬件复位（Si24R1、ICM45686）
										peripheral_reset();
										// 无论当前状态，强制复位
										delay_ms(3);
								}
						} else if (sync->current_command == CTRL_SIGNAL_RESET) {
							if (dev_state != DEV_STATE_IDLE) {
									// printf("Rst Recv\r\n");
									dev_state = DEV_STATE_IDLE;
									// 执行硬件复位（Si24R1、ICM45686）
									if (emergency_stopped) {
										peripheral_wakeup();
										delay_ms(3);
										emergency_stopped = 0;
									}
									peripheral_reset();
									// 实际上不会触发这些，RESET被上位机复用为初始化标志
							}
						} else if (sync->current_command == CTRL_SIGNAL_STOP) {
							if (dev_state == DEV_STATE_RECORDING || dev_state == DEV_STATE_PAUSED) {
								// printf("Stop Recv\r\n");
								// 进入停止录制状态
								dev_state = DEV_STATE_IDLE;
								ICM45686_EnterLowPower();
								// device_active = 0;
							}
								
						} else if (sync->current_command == CTRL_SIGNAL_PAUSE) {
							if (dev_state == DEV_STATE_RECORDING) {
								// printf("Pause Recv\r\n");
								// 进入暂停录制状态
								dev_state = DEV_STATE_PAUSED;
								// device_active = 0;
							}
								
						} else if (sync->current_command == CTRL_SIGNAL_RESUME) {
							if (dev_state == DEV_STATE_PAUSED) {
								// printf("Resume Recv\r\n");
								// 恢复录制状态
								align_tdma_slot();
								// delay_ms(4 + allocated_device_id * 4);
								dev_state = DEV_STATE_RECORDING;
								// device_active = 0;
							}
						} else if (sync->current_command == CTRL_SIGNAL_START) {
							  // 仅在准备就绪状态下可开始录制
							  if (dev_state == DEV_STATE_READY_FOR_RECORDING)  {
									ICM45686_EnterNormalMode();
									// device_active = 1;
									// printf("Start Recv\r\n");
									align_tdma_slot();
									dev_state = DEV_STATE_RECORDING;
								} 
						} else if (sync->current_command == CTRL_SIGNAL_SYNC) {
								// 保留
						} else if (sync->current_command == CTRL_SIGNAL_CALIBRATE) {
							  // 校准安装偏移
							  if (dev_state == DEV_STATE_IDLE || dev_state == DEV_STATE_PAUSED) {
										ICM45686_EnterNormalMode();
										align_tdma_slot();

										// 启动校准状态机
										ICM45686_CalibStart();
										dev_state = DEV_STATE_CALIBRATING;
								}
								
						}
						else
						{
						}
						// resync_tx_time(sync->global_timestamp);
						break;
				}

				case PACKET_TYPE_BEACON:
				{
					Payload_Control_t *beacon = &pkt->payload.ctrl;
					// 收到主控发来的同步帧
				  // 不更新STM32状态
					time_sync(beacon->global_timestamp);
				  
					break;
				}
				default:
						// 忽略非定义的包
						break;
		}
}

void resync_tx_time(uint32_t beacon_local_time) {
    // beacon_local_time = 收到信标时的 get_local_micros()
    // 计算自上次对齐后已过了多少个完整帧
    uint32_t elapsed = (uint32_t)(beacon_local_time - align_base_time);
    uint32_t frames_passed = elapsed / tdma_slot_us;
    // 重新锁定：下一个TX = 下一帧起点 + 自己的槽偏移
    next_tdma_tx_time = align_base_time 
                      + (frames_passed + 1) * tdma_slot_us
                      + tdma_slot_us * allocated_device_id;
}