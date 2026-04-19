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
#include "nav_waiter.h"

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


// 定义 Flash 最后一页的起始地址作为“软 UID”存放区
// STM32F103C8T6 (64K)  为 0x0800FC00
// STM32F103CBT6 (128K) 为 0x0801FC00
#define SOFT_UID_FLASH_ADDR 0x0800FC00 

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

						my_hash = get_uid_hash(); // 只计算一次my_hash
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
					  // printf("Send request after %dms\r\n", delay_slot);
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
							  // 仅在闲置状态下可开始录制
							  if (dev_state == DEV_STATE_IDLE)  {
									ICM45686_EnterNormalMode();
									// device_active = 1;
									// printf("Start Recv\r\n");
									align_tdma_slot();
									// delay_ms(4 + allocated_device_id * 4);
									dev_state = DEV_STATE_RECORDING;
								} 
						} else if (sync->current_command == CTRL_SIGNAL_SYNC) {
								// 保留
						}
						else
						{
						}
						resync_tx_time(sync->global_timestamp);
						break;
				}

				case PACKET_TYPE_BEACON:
				{
					Payload_Control_t *beacon = &pkt->payload.ctrl;
					// 收到主控发来的同步帧
				  // printf(".");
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

//uint8_t analyze_control_signal(const uint8_t *data, uint16_t len) {
//	if (len <
//			sizeof(CtrlSignalTypedef)) { // 用结构体实际大小校验，而非PAYLOAD_SIZE
//		printf("Invalid control signal length: %d, required: %d\r\n", len,
//					 sizeof(CtrlSignalTypedef));
//		return 0;
//	}

//	CtrlSignalTypedef ctrl_signal;
//	memcpy(&ctrl_signal, data, sizeof(CtrlSignalTypedef));
//	last_received_seq = ctrl_signal.sequence_num; // 设置最后收到包的序号

//	// 1. 校验和验证
//	if (calc_checksum(&ctrl_signal) != ctrl_signal.checksum) {
//		printf("Invalid checksum: received 0x%X, expected 0x%X\r\n",
//					 ctrl_signal.checksum, calc_checksum(&ctrl_signal));
//		return 0;
//	}

//	// 2. 版本号验证（高8位必须匹配）
//	if ((ctrl_signal.version_type & 0xFF00) != (VERSION_TYPE & 0xFF00)) {
//		printf("Version mismatch: received 0x%X, expected 0x%X\r\n",
//					 ctrl_signal.version_type, VERSION_TYPE);
//		return 0;
//	}

//	// 4. 目标ID验证
//	if (ctrl_signal.target_id != allocated_device_id &&
//			ctrl_signal.target_id != TARGET_BROADCAST) // 未分配ID时，接受自身ID或广播
//	{
//		printf("Ctrl not match (target: 0x%X, self: 0x%X)\r\n",
//					 ctrl_signal.target_id, allocated_device_id);
//		return 0;
//	}

//	// 5. 控制信号合法性验证（仅允许定义的位）
//	const uint8_t VALID_CTRL_MASK =
//			CTRL_SIGNAL_EMERGENCY_STOP | CTRL_SIGNAL_RESET | CTRL_SIGNAL_STOP |
//			CTRL_SIGNAL_PAUSE | CTRL_SIGNAL_RESUME | CTRL_SIGNAL_START |
//			CTRL_SIGNAL_CALIBRATE | CTRL_SIGNAL_SYNC;
//	if ((ctrl_signal.control_signal & ~VALID_CTRL_MASK) != 0) {
//		printf("Invalid ctrl signal bits: 0x%X\r\n", ctrl_signal.control_signal);
//		return 0;
//	}

//	// 6. 通信标志合法性验证
//	const uint8_t VALID_FLAG_MASK =
//			COMM_FLAG_SYN | COMM_FLAG_ACK | COMM_FLAG_URG | COMM_FLAG_RST |
//			COMM_FLAG_FIN | COMM_FLAG_PSH | COMM_FLAG_TIMEOUT | COMM_FLAG_ERROR;
//	if ((ctrl_signal.comm_flag & ~VALID_FLAG_MASK) != 0) {
//		printf("Invalid comm flag bits: 0x%X\r\n", ctrl_signal.comm_flag);
//		return 0;
//	}

//	// 7. 检查TTL
//	if (ctrl_signal.ttl <= 1) {
//		printf("TTL expired: %d, dropped\r\n", ctrl_signal.comm_flag);
//		return 0;
//	}

//	current_seq = ctrl_signal.acknowledged_seq; // 更新序列号
//	last_target_id = ctrl_signal.main_id;

//	// 8. 确认是否需要发送ACK回复/处理
//	if (ctrl_signal.flags_extended & FLAG_VALID_SIGNAL) {
//		//		if(ctrl_signal.packet_type & PACKET_TYPE_HANDSHAKES)
//		//		{
//		//			acknowledged_seq = current_seq + 1;
//		//		}
//		// 优先级1：紧急停止信号（最高优先级）: RST + EMERGENCY_STOP
//		if ((ctrl_signal.comm_flag & COMM_FLAG_RST) &&
//				(ctrl_signal.control_signal & CTRL_SIGNAL_EMERGENCY_STOP)) {
//			printf("Emergency stop signal received (seq: %u)\r\n",
//						 ctrl_signal.sequence_num);
//			// 强制重置设备状态
//			dev_state = DEV_STATE_IDLE;
//			confirm_timeout = nowtime;
//			emergency_stopped = 1;
//			emergency_stop(); // 调用紧急停止
//			delay_ms(100);
//			// 执行硬件复位（Si24R1、ICM45686）
//			peripheral_reset();
//			// 无论当前状态，强制复位
//			delay_ms(20);
//			device_active = 1;
//			send_ack(&current_seq, last_target_id, COMM_FLAG_ACK,
//							 CTRL_SIGNAL_EMERGENCY_STOP, "Emergency stop confirmed",
//							 PACKET_TYPE_CONTROL, FLAG_EXTENDED_EMPTY);
//			return 1;
//		}

//		// 优先级2：复位信号: RST + RESET
//		if ((ctrl_signal.comm_flag & COMM_FLAG_RST) &&
//				(ctrl_signal.control_signal & CTRL_SIGNAL_RESET)) {
//			printf("Reset signal received (seq: %u)\r\n", ctrl_signal.sequence_num);

//			dev_state = DEV_STATE_IDLE;
//			confirm_timeout = nowtime;
//			// 执行硬件复位（Si24R1、ICM45686）
//			if (emergency_stopped) {
//				peripheral_wakeup();
//				delay_ms(30);
//			}
//			peripheral_reset();
//			// 无论当前状态，强制复位
//			delay_ms(20);
//			device_active = 1;
//			send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
//							 "Reset confirmed", PACKET_TYPE_CONTROL, FLAG_EXTENDED_EMPTY);

//			return 1;
//		}

//		// 优先级3：数据记录控制（PSH标志下，按控制信号优先级处理）
//		if (ctrl_signal.comm_flag & COMM_FLAG_PSH) {
//			// 3.1 停止录制（最高优先级） CTRL_SIGNAL_STOP
//			if (ctrl_signal.control_signal & CTRL_SIGNAL_STOP) {
//				printf("Stop recording signal received (seq: %u)\r\n",
//							 ctrl_signal.sequence_num);
//				delay_ms(2);
//				send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_STOP,
//								 "ACK for Stop signal", PACKET_TYPE_CONTROL,
//								 FLAG_EXTENDED_EMPTY);
//				// 进入停止录制状态
//				dev_state = DEV_STATE_IDLE;
//				ICM45686_EnterLowPower();
//				device_active = 0;
//				// 重置保活计时器，避免立即触发keepalive
//				NVIC_DisableIRQ(EXTI0_IRQn);
//				keepalive_timestamp = nowtime;
//				NVIC_EnableIRQ(EXTI0_IRQn);
//				delay_ms(20);
//				return 1;
//			}
//			// 3.2 暂停录制 CTRL_SIGNAL_PAUSE
//			else if (ctrl_signal.control_signal & CTRL_SIGNAL_PAUSE) {
//				printf("Pause signal received (seq: %u)\r\n", ctrl_signal.sequence_num);
//				delay_ms(2);
//				send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE,
//								 "ACK for Pause signal", PACKET_TYPE_CONTROL,
//								 FLAG_EXTENDED_EMPTY);
//				// 暂停录制
//				delay_ms(20);
//				dev_state = DEV_STATE_PAUSED;
//				return 1;
//			}
//			// 3.3 恢复录制 CTRL_SIGNAL_RESUME
//			else if (ctrl_signal.control_signal & CTRL_SIGNAL_RESUME) {
//				printf("Resume signal received (seq: %u)\r\n",
//							 ctrl_signal.sequence_num);
//				// 已收到最终确认，恢复录制
//				if (handshake_for_control_signal(&ctrl_signal, CTRL_SIGNAL_RESUME,
//																				 "RESUME") == 1) {
//					// 恢复录制状态
//					delay_ms(40 + allocated_device_id * 20);
//					dev_state = DEV_STATE_RECORDING;
//					return 1;
//				} else {
//					confirm_timeout = nowtime;
//				}
//				return 1;

//			}
//			// 3.4 开始录制 CTRL_SIGNAL_START
//			else if (ctrl_signal.control_signal & CTRL_SIGNAL_START) {
//				printf("Start recording signal received (seq: %u)\r\n",
//							 ctrl_signal.sequence_num);
//				time_sync(ctrl_signal.timestamp);
//					// 在 time_sync 之后立即设置
//					// confirm_timeout，确保不会被中断穿插 禁用中断瞬间保证原子性
//					NVIC_DisableIRQ(EXTI0_IRQn);
//					confirm_timeout = nowtime;
//					NVIC_EnableIRQ(EXTI0_IRQn);
//					// 开始录制
//					if (device_active == 0) {
//						ICM45686_EnterNormalMode();
//						device_active = 1;
//					}
//					delay_ms(40 + allocated_device_id * 20);
//					dev_state = DEV_STATE_RECORDING;
//				return 1;
//			}
//			// 3.5 其他PSH信号（TODO）
//			else {

//				return 1;
//			}
//		}

//		// 优先级4：SYN同步信号（三次握手初始化）
//		if (ctrl_signal.comm_flag & COMM_FLAG_SYN &&
//				ctrl_signal.packet_type & PACKET_TYPE_HANDSHAKES &&
//				ctrl_signal.packet_type & PACKET_TYPE_INITIALIZE) {
//			printf("Pairing: 1st SYN handshake received (seq: %u)\r\n",
//						 ctrl_signal.sequence_num);
//			handshaking = 1;
//			srand((unsigned int)(nowtime + ctrl_signal.timestamp +
//													 ctrl_signal.sequence_num));

//			// 生成随机设备ID（1-254）
//			allocated_device_id = rand() % 0xFC + 0x01;

//			// 1. 生成本机单播地址
//			SI24R1_GenerateUnicastAddr(local_unicast_addr);
//			printf("Generated uniaddr: %02X %02X %02X %02X %02X\r\n",
//						 local_unicast_addr[0], local_unicast_addr[1],
//						 local_unicast_addr[2], local_unicast_addr[3],
//						 local_unicast_addr[4]);

//			// 2. 立即启用双地址监听
//			SI24R1_EnableDualAddressListening(local_unicast_addr, RX_ADDRESS);
//			printf("Dual address listening\r\n");

//			// 3. 同步时间戳
//			time_sync(ctrl_signal.timestamp);

//			// 3.5 重置超时计时器，确保在时间戳同步后立即开始计时
//			// NVIC_DisableIRQ(EXTI0_IRQn);
//			confirm_timeout = nowtime;
//			// NVIC_EnableIRQ(EXTI0_IRQn);

//			// 4. 发送第二次握手包（携带单播地址）
//			send_ack(&current_seq, last_target_id, COMM_FLAG_ACK | COMM_FLAG_SYN,
//							 CTRL_SIGNAL_START, "SYN acknowledged, unicast addr sent",
//							 PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
//							 FLAG_VALID_SIGNAL);

//			dev_state = DEV_STATE_HANDSHAKE;

//			// 5. 保存第二次握手包的序列号，用于超时重传
//			// current_seq在send_ack中已经递增，所以第二次握手包的序列号是current_seq
//			handshake_seq = current_seq;

//			return 1;
//		}

//		// 优先级5：ACK确认信号，三次握手
//		if (ctrl_signal.comm_flag & COMM_FLAG_ACK) {
//			// 处理初始化SYN三次握手的第三次ACK
//			if (ctrl_signal.control_signal & CTRL_SIGNAL_START &&
//					ctrl_signal.packet_type & PACKET_TYPE_INITIALIZE &&
//					ctrl_signal.packet_type & PACKET_TYPE_HANDSHAKES &&
//					dev_state == DEV_STATE_HANDSHAKE) {
//				printf("3rd handshake received (seq: %d, ID: %u)\r\n",
//							 ctrl_signal.sequence_num, ctrl_signal.alloc_id);
//				allocated_device_id = ctrl_signal.alloc_id;
//				send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, 0x00,
//								 "Pairing: Handshake completed",
//								 PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
//								 FLAG_EXTENDED_EMPTY);
//				printf("Connection established\r\n");
//				device_active = 1;
//				initialize();
//				handshaking = 0;
//				dev_state = DEV_STATE_IDLE; // 握手完成，回到空闲
//				// 确保保活计时器从当前时间开始，避免立即触发keepalive
//				NVIC_DisableIRQ(EXTI0_IRQn);
//				keepalive_timestamp = nowtime;
//				confirm_timeout = nowtime;
//				NVIC_EnableIRQ(EXTI0_IRQn);
//				return 1;
//			}
//			// 处理其他信号的二次确认（第三次握手）
//			else if (dev_state == DEV_STATE_WAIT_CONFIRM) {

//				// RESUME：恢复录制
//				if (ctrl_signal.control_signal & CTRL_SIGNAL_RESUME) {
//					// 不再立即启动操作，而是进入ARMED状态
//					dev_state = DEV_STATE_ARMED;
//					NVIC_DisableIRQ(EXTI0_IRQn);
//					confirm_timeout = nowtime;
//					NVIC_EnableIRQ(EXTI0_IRQn);
//					printf("Confirm for Resume recoring received (seq: %u)\r\n",
//								 ctrl_signal.sequence_num);
//				}
//				// START：启动录制
//				else if (ctrl_signal.control_signal & CTRL_SIGNAL_START) {
//					// 不再立即启动操作，而是进入ARMED状态
//					dev_state = DEV_STATE_ARMED;
//					NVIC_DisableIRQ(EXTI0_IRQn);
//					confirm_timeout = nowtime;
//					NVIC_EnableIRQ(EXTI0_IRQn);
//					printf("3rd Confirm for Start recoring received (seq: %u)\r\n",
//								 ctrl_signal.sequence_num);
//				} else {
//					printf("3rd Confirm received (seq: %u), but it should not use "
//								 "handshakes\r\n",
//								 ctrl_signal.sequence_num);
//				}
//				SI24R1_RX_Mode(); // 强制置位
//				return 1;
//			}
//			return 1;
//		}

//		// 优先级6：错误/超时信号
//		if (ctrl_signal.comm_flag & (COMM_FLAG_ERROR | COMM_FLAG_TIMEOUT)) {
//			printf("Error/timeout signal received (seq: %u, flag: 0x%X)\r\n",
//						 ctrl_signal.sequence_num, ctrl_signal.comm_flag);
//			// TODO: 处理错误重传逻辑
//			return 1;
//		}

//		// 优先级7：校准信号（仅在非录制状态有效）
//		if (ctrl_signal.comm_flag & 0x00 &&
//				ctrl_signal.control_signal & CTRL_SIGNAL_CALIBRATE) {
//			if (dev_state == DEV_STATE_RECORDING) {
//				printf("Calibration signal received (seq: %u)\r\n",
//							 ctrl_signal.sequence_num);
//				ICM45686_CalibrateGyro();
//				delay_ms(20);
//				send_ack(&current_seq, last_target_id, COMM_FLAG_ACK,
//								 CTRL_SIGNAL_CALIBRATE, "Calibration started",
//								 PACKET_TYPE_CONTROL, FLAG_EXTENDED_EMPTY);
//			} else {
//				printf("Calibration ignored, device is not recording (seq: %u)\r\n",
//							 ctrl_signal.sequence_num);
//				send_ack(&current_seq, last_target_id, COMM_FLAG_ERROR,
//								 CTRL_SIGNAL_CALIBRATE,
//								 "Calibration invalid in recording state", PACKET_TYPE_CONTROL,
//								 FLAG_EXTENDED_EMPTY);
//			}
//			return 1;
//		}

//		// 优先级8：时间戳同步信号
//		// TODO: 等待ESP32实现
//		if (ctrl_signal.control_signal & CTRL_SIGNAL_SYNC) {
//			printf("Timestamp sync signal received (seq: %u)\r\n",
//						 ctrl_signal.sequence_num);

//			// 同步时间戳（同SYN处理逻辑）
//			time_sync(ctrl_signal.timestamp);
//			send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_SYNC,
//							 "Timestamp synchronized", PACKET_TYPE_CONTROL,
//							 FLAG_EXTENDED_EMPTY);
//			return 1;
//		}
//	} else {
//			printf("Signal received (seq: %u), no need for response\r\n",
//						 ctrl_signal.sequence_num);
//			return 1;
//		}

//	// 未识别信号
//	printf("Unrecognized control signal (flag: 0x%X, signal: 0x%X)\r\n",
//				 ctrl_signal.comm_flag, ctrl_signal.control_signal);
//	//	send_ack(&current_seq, last_target_id, COMM_FLAG_ERROR, 0x00,
//	//					 "Unrecognized signal", PACKET_TYPE_CONTROL, FLAG_VALID_SIGNAL);
//	return 0;
//}

//// 收到PSH控制信号后的使用三次握手的通用处理程序
//uint8_t handshake_for_control_signal(const CtrlSignalTypedef *ctrl_signal,
//																		 uint8_t ctrl_flag, const char *msg) {

//	// 根据当前状态判断是第一次请求还是最终启动
//	if (dev_state == DEV_STATE_ARMED) {
//		// 第二阶段：最终启动命令
//		printf("Final %s command confirmed.\r\n", msg);
//		return 1;
//	} else if (dev_state == DEV_STATE_IDLE || dev_state == DEV_STATE_PAUSED) {
//		printf("1st %s signal received (seq: %u)\r\n", msg,
//					 ctrl_signal->sequence_num);
//		send_ack(&current_seq, last_target_id, COMM_FLAG_SYN | COMM_FLAG_ACK,
//						 ctrl_flag, "2nd Handshake for control signal",
//						 ctrl_signal->packet_type, FLAG_VALID_SIGNAL);
//		dev_state = DEV_STATE_WAIT_CONFIRM;
//		return 0;
//	} else {
//		return -1;
//	}
//}

//uint8_t send_keepalive() {
//	// 准备数据
//	memset((void *)&send_ctrl_packet, 0, sizeof(CtrlSignalTypedef));
//	send_ctrl_packet.main_id = allocated_device_id;
//	send_ctrl_packet.target_id = last_target_id;
//	send_ctrl_packet.version_type = VERSION_TYPE;
//	send_ctrl_packet.control_signal = CTRL_SIGNAL_SYNC;
//	send_ctrl_packet.comm_flag = COMM_FLAG_SYN;
//	send_ctrl_packet.timestamp = nowtime;
//	send_ctrl_packet.sequence_num = current_seq;
//	send_ctrl_packet.sequence_num = current_seq + 1; // 序列号

//	// 填充单播地址（仅在地址已生成时）
//	if (memcmp(local_unicast_addr, "\x00\x00\x00\x00\x00", 5) != 0) {
//		memcpy((uint8_t *)send_ctrl_packet.unicast_addr, local_unicast_addr, 5);
//	}

//	// 发送数据
//	return send_ctrl_signal((CtrlSignalTypedef *)&send_ctrl_packet, "Keep-Alive",
//													PACKET_TYPE_KEEP_ALIVE, FLAG_VALID_SIGNAL);
//}