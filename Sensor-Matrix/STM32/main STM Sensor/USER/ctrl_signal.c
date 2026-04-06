/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller

  Version 1.2.2, 260227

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

#include <stddef.h> // 需包含此头文件以使用offsetof
#include <stdlib.h>

#include <stdint.h>
#include <string.h>

extern uint8_t data_recording;
extern uint8_t device_active;
extern uint8_t allocated_device_id;
extern uint32_t current_seq;
extern uint32_t acknowledged_seq;
extern uint32_t last_received_seq;   // 最后成功接收的包序列号
extern uint32_t nak_waiting_for_seq; // 正在等待重传的序列号
extern uint32_t last_tx_time;

extern rx_queue_t rx_queue;
extern tx_queue_t tx_queue;
extern tx_queue_t tx_ctrl_queue;
extern uint8_t local_unicast_addr[5];
extern const uint8_t RX_ADDRESS[5]; // 引用Si24R1中的广播地址

extern DeviceState dev_state;
extern NakStatus nak_status;

volatile CtrlSignalTypedef send_ctrl_packet;
volatile uint32_t main_timestamp;
volatile uint8_t handshaking = 0;
volatile uint8_t emergency_stopped = 0;

// 校验和计算函数
uint8_t calc_checksum(const CtrlSignalTypedef *signal) {
  uint16_t sum = 0;
  const uint8_t *data = (const uint8_t *)signal;
  uint16_t total_len = sizeof(CtrlSignalTypedef);

  for (uint16_t i = 0; i < total_len; i++) {
    // 跳过checksum成员自身的字节
    if (i == offsetof(CtrlSignalTypedef, checksum)) {
      continue;
    }
    sum += data[i];
  }
  return (uint8_t)(sum & 0xFF); // 取低8位
}

// 对主机发来的数据包发送ACK，可以自定义ack内容
uint8_t send_ack(uint32_t *last_seq_num, uint8_t target_id, uint8_t comm_flag,
                 uint8_t control_signal, const char *extra_info,
                 uint8_t packet_type, uint8_t flag_extended) {
  // 准备ack数据
  memset((void *)&send_ctrl_packet, 0, sizeof(CtrlSignalTypedef));
  send_ctrl_packet.main_id = allocated_device_id;
  send_ctrl_packet.target_id = target_id;
  send_ctrl_packet.version_type = VERSION_TYPE;

  send_ctrl_packet.control_signal = control_signal;
  send_ctrl_packet.comm_flag = comm_flag;
  send_ctrl_packet.timestamp = nowtime;
  send_ctrl_packet.sequence_num = (*last_seq_num); // 序列号

  // 填充单播地址（仅在地址已生成时）
  if (memcmp(local_unicast_addr, "\x00\x00\x00\x00\x00", 5) != 0) {
    memcpy((uint8_t *)send_ctrl_packet.unicast_addr, local_unicast_addr, 5);
  }

  // 使用随机退避避免冲突
	uint8_t fallback_num = allocated_device_id % 12;
  uint32_t random_delay =
      2 * (rand() % 20 + fallback_num); // 1-55ms随机延时，间隔6ms
  // printf("#%d: Delay %d ms\r\n", allocated_device_id, random_delay);
  delay_ms(random_delay);

  // 发送数据
  return send_ctrl_signal((CtrlSignalTypedef *)&send_ctrl_packet, extra_info,
                          packet_type, flag_extended);
}

// 发送控制信号
// extra_info: 附加信息, 并不会实际发送
uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info,
                         uint8_t packet_type, uint8_t flag_extended) {
  // 填充预留区
  for (uint8_t i = 0; i < RESERVED_SIZE; i++) {
    ctrl_signal->reserved[i] = 0x00;
  }
  ctrl_signal->version_type = VERSION_TYPE; // 版本信息
  ctrl_signal->acknowledged_seq = ctrl_signal->sequence_num + 1;
  if (ctrl_signal->ttl == 0) {
    ctrl_signal->ttl = 5;
  }
  ctrl_signal->packet_type = packet_type;
  ctrl_signal->flags_extended = flag_extended;

  // 计算校验和
  ctrl_signal->checksum = calc_checksum(ctrl_signal); // 校验和

  //  printf("Ctrl packet To be sent: ");
  //  uint8_t *ctrl_signal_ptr = (uint8_t *)ctrl_signal;
  //  for (int i = 0; i < PAYLOAD_SIZE; i++) {
  //    printf("%02X ", ctrl_signal_ptr[i]);
  //  }
  //  printf("\r\n");
  tx_queue_put(&tx_ctrl_queue, (uint8_t *)ctrl_signal,
               ctrl_signal->sequence_num, ctrl_signal->timestamp);
  uint8_t status;
  uint32_t tx_timeout = 0;

  // 发送前禁用中断，避免SPI冲突
  NVIC_DisableIRQ(EXTI0_IRQn);

  // 切换到发送模式
  SI24R1_TX_Mode();
  // 发送数据包
  SI24R1_TxPacket((uint8_t *)(ctrl_signal));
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
  }

  SI24R1_RX_Mode();

  // 发送完成后重新使能中断
  NVIC_EnableIRQ(EXTI0_IRQn);

  // 打印发送结果
  if (status & TX_DS) {
    printf("#%02X Sent [%u] (ACK) : %s\r\n",
           ctrl_signal->main_id, ctrl_signal->sequence_num, extra_info);
  } else if (status & MAX_RT) {
    printf("#%02X Sent [%u] (MAX RT) : %s\r\n",
           ctrl_signal->main_id, ctrl_signal->sequence_num, extra_info);
  } else {
    printf("#%02X Sent [%u] (timeout) : %s\r\n",
           ctrl_signal->main_id, ctrl_signal->sequence_num, extra_info);
  }


  return 0;
}

uint8_t time_sync(uint32_t host_timestamp_us) {
  // 时间戳同步：以主机timestamp为基准重置本地时间
  // 主机timestamp单位：微秒；本地nowtime单位：100微秒（由TIM3维护）
  nowtime = host_timestamp_us / 100; // 转换为本地时间单位
  TIM3->CNT = 0;                     // 重置定时器计数器，确保同步精度
  return 1;
}

uint8_t analyze_control_signal(const uint8_t *data, uint16_t len) {
  if (len <
      sizeof(CtrlSignalTypedef)) { // 用结构体实际大小校验，而非PAYLOAD_SIZE
    printf("Invalid control signal length: %d, required: %d\r\n", len,
           sizeof(CtrlSignalTypedef));
    return 0;
  }

  CtrlSignalTypedef ctrl_signal;
  memcpy(&ctrl_signal, data, sizeof(CtrlSignalTypedef));
  last_received_seq = ctrl_signal.sequence_num; // 设置最后收到包的序号

  // 1. 校验和验证
  if (calc_checksum(&ctrl_signal) != ctrl_signal.checksum) {
    printf("Invalid checksum: received 0x%X, expected 0x%X\r\n",
           ctrl_signal.checksum, calc_checksum(&ctrl_signal));
    // 发出NAK重传
    nak_retransmit_request(last_received_seq);
    return 0;
  }

  // 2. 版本号验证（高8位必须匹配）
  if ((ctrl_signal.version_type & 0xFF00) != (VERSION_TYPE & 0xFF00)) {
    printf("Version mismatch: received 0x%X, expected 0x%X\r\n",
           ctrl_signal.version_type, VERSION_TYPE);
    return 0;
  }

  // 4. 目标ID验证
  if (ctrl_signal.target_id != allocated_device_id &&
      ctrl_signal.target_id != TARGET_BROADCAST) // 未分配ID时，接受自身ID或广播
  {
    printf("Ctrl not match (target: 0x%X, self: 0x%X)\r\n",
           ctrl_signal.target_id, allocated_device_id);
    return 0;
  }

  // 5. 控制信号合法性验证（仅允许定义的位）
  const uint8_t VALID_CTRL_MASK =
      CTRL_SIGNAL_EMERGENCY_STOP | CTRL_SIGNAL_RESET | CTRL_SIGNAL_STOP |
      CTRL_SIGNAL_PAUSE | CTRL_SIGNAL_RESUME | CTRL_SIGNAL_START |
      CTRL_SIGNAL_CALIBRATE | CTRL_SIGNAL_SYNC;
  if ((ctrl_signal.control_signal & ~VALID_CTRL_MASK) != 0) {
    printf("Invalid ctrl signal bits: 0x%X\r\n", ctrl_signal.control_signal);
    return 0;
  }

  // 6. 通信标志合法性验证
  const uint8_t VALID_FLAG_MASK =
      COMM_FLAG_SYN | COMM_FLAG_ACK | COMM_FLAG_URG | COMM_FLAG_RST |
      COMM_FLAG_FIN | COMM_FLAG_PSH | COMM_FLAG_TIMEOUT | COMM_FLAG_ERROR;
  if ((ctrl_signal.comm_flag & ~VALID_FLAG_MASK) != 0) {
    printf("Invalid comm flag bits: 0x%X\r\n", ctrl_signal.comm_flag);
    return 0;
  }

  // 7. 检查TTL
  if (ctrl_signal.ttl <= 1) {
    printf("TTL expired: %d, dropped\r\n", ctrl_signal.comm_flag);
    return 0;
  }

  current_seq = ctrl_signal.acknowledged_seq; // 更新序列号
  last_target_id = ctrl_signal.main_id;

  // 8. 确认是否需要发送ACK回复/处理
  if (ctrl_signal.flags_extended & FLAG_VALID_SIGNAL) {
    //		if(ctrl_signal.packet_type & PACKET_TYPE_HANDSHAKES)
    //		{
    //			acknowledged_seq = current_seq + 1;
    //		}
    // 优先级1：紧急停止信号（最高优先级）: RST + EMERGENCY_STOP
    if ((ctrl_signal.comm_flag & COMM_FLAG_RST) &&
        (ctrl_signal.control_signal & CTRL_SIGNAL_EMERGENCY_STOP)) {
      printf("Emergency stop signal received (seq: %u)\r\n",
             ctrl_signal.sequence_num);
      // 强制重置设备状态
      dev_state = DEV_STATE_IDLE;
      confirm_timeout = nowtime;
      emergency_stopped = 1;
      emergency_stop(); // 调用紧急停止
      delay_ms(100);
      // 执行硬件复位（Si24R1、ICM45686）
      peripheral_reset();
      // 无论当前状态，强制复位
      delay_ms(20);
      device_active = 1;
      send_ack(&current_seq, last_target_id, COMM_FLAG_ACK,
               CTRL_SIGNAL_EMERGENCY_STOP, "Emergency stop confirmed",
               PACKET_TYPE_CONTROL, FLAG_EXTENDED_EMPTY);
      return 1;
    }

    // 优先级2：复位信号: RST + RESET
    if ((ctrl_signal.comm_flag & COMM_FLAG_RST) &&
        (ctrl_signal.control_signal & CTRL_SIGNAL_RESET)) {
      printf("Reset signal received (seq: %u)\r\n", ctrl_signal.sequence_num);

      dev_state = DEV_STATE_IDLE;
      confirm_timeout = nowtime;
      // 执行硬件复位（Si24R1、ICM45686）
      if (emergency_stopped) {
        peripheral_wakeup();
        delay_ms(30);
      }
      peripheral_reset();
      // 无论当前状态，强制复位
      delay_ms(20);
      device_active = 1;
      send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_RESET,
               "Reset confirmed", PACKET_TYPE_CONTROL, FLAG_EXTENDED_EMPTY);

      return 1;
    }

    // 优先级3：数据记录控制（PSH标志下，按控制信号优先级处理）
    if (ctrl_signal.comm_flag & COMM_FLAG_PSH) {
      // 3.1 停止录制（最高优先级） CTRL_SIGNAL_STOP
      if (ctrl_signal.control_signal & CTRL_SIGNAL_STOP) {
        printf("Stop recording signal received (seq: %u)\r\n",
               ctrl_signal.sequence_num);
        delay_ms(2);
        send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_STOP,
                 "ACK for Stop signal", PACKET_TYPE_CONTROL,
                 FLAG_EXTENDED_EMPTY);
        // 进入停止录制状态
        dev_state = DEV_STATE_IDLE;
        ICM45686_EnterLowPower();
        device_active = 0;
        // 重置保活计时器，避免立即触发keepalive
        NVIC_DisableIRQ(EXTI0_IRQn);
        keepalive_timestamp = nowtime;
        NVIC_EnableIRQ(EXTI0_IRQn);
        delay_ms(20);
        return 1;
      }
      // 3.2 暂停录制 CTRL_SIGNAL_PAUSE
      else if (ctrl_signal.control_signal & CTRL_SIGNAL_PAUSE) {
        printf("Pause signal received (seq: %u)\r\n", ctrl_signal.sequence_num);
        delay_ms(2);
        send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_PAUSE,
                 "ACK for Pause signal", PACKET_TYPE_CONTROL,
                 FLAG_EXTENDED_EMPTY);
        // 暂停录制
        delay_ms(20);
        dev_state = DEV_STATE_PAUSED;
        return 1;
      }
      // 3.3 恢复录制 CTRL_SIGNAL_RESUME
      else if (ctrl_signal.control_signal & CTRL_SIGNAL_RESUME) {
        printf("Resume signal received (seq: %u)\r\n",
               ctrl_signal.sequence_num);
        // 已收到最终确认，恢复录制
        if (handshake_for_control_signal(&ctrl_signal, CTRL_SIGNAL_RESUME,
                                         "RESUME") == 1) {
          // 恢复录制状态
          delay_ms(40 + allocated_device_id * 20);
          dev_state = DEV_STATE_RECORDING;
          return 1;
        } else {
          confirm_timeout = nowtime;
        }
        return 1;

      }
      // 3.4 开始录制 CTRL_SIGNAL_START
      else if (ctrl_signal.control_signal & CTRL_SIGNAL_START) {
        printf("Start recording signal received (seq: %u)\r\n",
               ctrl_signal.sequence_num);
        // 已收到最终确认，开始录制
        uint8_t start_recording_result = handshake_for_control_signal(
            &ctrl_signal, CTRL_SIGNAL_START, "START");
        if (start_recording_result == 1) {
          time_sync(ctrl_signal.timestamp);
          // 在 time_sync 之后立即设置
          // confirm_timeout，确保不会被中断穿插 禁用中断瞬间保证原子性
          NVIC_DisableIRQ(EXTI0_IRQn);
          confirm_timeout = nowtime;
          NVIC_EnableIRQ(EXTI0_IRQn);
          // 开始录制
          if (device_active == 0) {
            ICM45686_EnterNormalMode();
            device_active = 1;
          }
          delay_ms(40 + allocated_device_id * 20);
          dev_state = DEV_STATE_RECORDING;
        } else if (start_recording_result == 0) {
          delay_ms(5);
          confirm_timeout = nowtime;
          last_tx_time = nowtime;
        } else {
          return 0;
        }
        return 1;
      }
      // 3.5 其他PSH信号（TODO）
      else {

        return 1;
      }
    }

    // 优先级4：SYN同步信号（三次握手初始化）
    if (ctrl_signal.comm_flag & COMM_FLAG_SYN &&
        ctrl_signal.packet_type & PACKET_TYPE_HANDSHAKES &&
        ctrl_signal.packet_type & PACKET_TYPE_INITIALIZE) {
      printf("Pairing: 1st SYN handshake received (seq: %u)\r\n",
             ctrl_signal.sequence_num);
      handshaking = 1;
      srand((unsigned int)(nowtime + ctrl_signal.timestamp +
                           ctrl_signal.sequence_num));

      // 生成随机设备ID（1-254）
      allocated_device_id = rand() % 0xFC + 0x01;

      // 1. 生成本机单播地址
      SI24R1_GenerateUnicastAddr(local_unicast_addr);
      printf("Generated uniaddr: %02X %02X %02X %02X %02X\r\n",
             local_unicast_addr[0], local_unicast_addr[1],
             local_unicast_addr[2], local_unicast_addr[3],
             local_unicast_addr[4]);

      // 2. 立即启用双地址监听
      SI24R1_EnableDualAddressListening(local_unicast_addr, RX_ADDRESS);
      printf("Dual address listening\r\n");

      // 3. 同步时间戳
      time_sync(ctrl_signal.timestamp);

      // 3.5 重置超时计时器，确保在时间戳同步后立即开始计时
      NVIC_DisableIRQ(EXTI0_IRQn);
      confirm_timeout = nowtime;
      NVIC_EnableIRQ(EXTI0_IRQn);

      // 4. 发送第二次握手包（携带单播地址）
      send_ack(&current_seq, last_target_id, COMM_FLAG_ACK | COMM_FLAG_SYN,
               CTRL_SIGNAL_START, "SYN acknowledged, unicast addr sent",
               PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
               FLAG_VALID_SIGNAL);

      dev_state = DEV_STATE_HANDSHAKE;

      // 5. 保存第二次握手包的序列号，用于超时重传
      // current_seq在send_ack中已经递增，所以第二次握手包的序列号是current_seq
      handshake_seq = current_seq;

      // 6. 重置重试计数
      nak_retry_count = NAK_MAX_RETRY_COUNT;

      return 1;
    }

    // 优先级5：ACK确认信号，三次握手
    if (ctrl_signal.comm_flag & COMM_FLAG_ACK) {
      // 处理初始化SYN三次握手的第三次ACK
      if (ctrl_signal.control_signal & CTRL_SIGNAL_START &&
          ctrl_signal.packet_type & PACKET_TYPE_INITIALIZE &&
          ctrl_signal.packet_type & PACKET_TYPE_HANDSHAKES &&
          dev_state == DEV_STATE_HANDSHAKE) {
        printf("3rd handshake received (seq: %d, ID: %u)\r\n",
               ctrl_signal.sequence_num, ctrl_signal.alloc_id);
        allocated_device_id = ctrl_signal.alloc_id;
        send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, 0x00,
                 "Pairing: Handshake completed",
                 PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE,
                 FLAG_EXTENDED_EMPTY);
        printf("Connection established\r\n");
        device_active = 1;
        initialize();
        handshaking = 0;
        dev_state = DEV_STATE_IDLE; // 握手完成，回到空闲
        // 确保保活计时器从当前时间开始，避免立即触发keepalive
        NVIC_DisableIRQ(EXTI0_IRQn);
        keepalive_timestamp = nowtime;
        confirm_timeout = nowtime;
        NVIC_EnableIRQ(EXTI0_IRQn);
        // 重置重试计数
        nak_retry_count = NAK_MAX_RETRY_COUNT;
        return 1;
      }
      // 处理其他信号的二次确认（第三次握手）
      else if (dev_state == DEV_STATE_WAIT_CONFIRM) {

        // RESUME：恢复录制
        if (ctrl_signal.control_signal & CTRL_SIGNAL_RESUME) {
          // 不再立即启动操作，而是进入ARMED状态
          dev_state = DEV_STATE_ARMED;
          NVIC_DisableIRQ(EXTI0_IRQn);
          confirm_timeout = nowtime;
          NVIC_EnableIRQ(EXTI0_IRQn);
          printf("Confirm for Resume recoring received (seq: %u)\r\n",
                 ctrl_signal.sequence_num);
        }
        // START：启动录制
        else if (ctrl_signal.control_signal & CTRL_SIGNAL_START) {
          // 不再立即启动操作，而是进入ARMED状态
          dev_state = DEV_STATE_ARMED;
          NVIC_DisableIRQ(EXTI0_IRQn);
          confirm_timeout = nowtime;
          NVIC_EnableIRQ(EXTI0_IRQn);
          printf("3rd Confirm for Start recoring received (seq: %u)\r\n",
                 ctrl_signal.sequence_num);
        } else {
          printf("3rd Confirm received (seq: %u), but it should not use "
                 "handshakes\r\n",
                 ctrl_signal.sequence_num);
        }
        SI24R1_RX_Mode(); // 强制置位
        return 1;
      }
      return 1;
    }

    // 优先级6：错误/超时信号
    if (ctrl_signal.comm_flag & (COMM_FLAG_ERROR | COMM_FLAG_TIMEOUT)) {
      printf("Error/timeout signal received (seq: %u, flag: 0x%X)\r\n",
             ctrl_signal.sequence_num, ctrl_signal.comm_flag);
      // TODO: 处理错误重传逻辑
      return 1;
    }

    // 优先级7：校准信号（仅在非录制状态有效）
    if (ctrl_signal.comm_flag & 0x00 &&
        ctrl_signal.control_signal & CTRL_SIGNAL_CALIBRATE) {
      if (dev_state == DEV_STATE_RECORDING) {
        printf("Calibration signal received (seq: %u)\r\n",
               ctrl_signal.sequence_num);
        ICM45686_CalibrateGyro();
        delay_ms(20);
        send_ack(&current_seq, last_target_id, COMM_FLAG_ACK,
                 CTRL_SIGNAL_CALIBRATE, "Calibration started",
                 PACKET_TYPE_CONTROL, FLAG_EXTENDED_EMPTY);
      } else {
        printf("Calibration ignored, device is not recording (seq: %u)\r\n",
               ctrl_signal.sequence_num);
        send_ack(&current_seq, last_target_id, COMM_FLAG_ERROR,
                 CTRL_SIGNAL_CALIBRATE,
                 "Calibration invalid in recording state", PACKET_TYPE_CONTROL,
                 FLAG_EXTENDED_EMPTY);
      }
      return 1;
    }

    // 优先级8：时间戳同步信号
    // TODO: 等待ESP32实现
    if (ctrl_signal.control_signal & CTRL_SIGNAL_SYNC) {
      printf("Timestamp sync signal received (seq: %u)\r\n",
             ctrl_signal.sequence_num);

      // 同步时间戳（同SYN处理逻辑）
      time_sync(ctrl_signal.timestamp);
      send_ack(&current_seq, last_target_id, COMM_FLAG_ACK, CTRL_SIGNAL_SYNC,
               "Timestamp synchronized", PACKET_TYPE_CONTROL,
               FLAG_EXTENDED_EMPTY);
      return 1;
    }
  } else if (ctrl_signal.flags_extended & FLAG_IS_RETRANSMIT) // 收到了重传包
  {
    if (ctrl_signal.packet_type &
        PACKET_TYPE_NAK_RETRANSMIT_REQUEST) // 要求重传
    {
      printf("NAK signal(TIMEOUT) received (seq: %u)\r\n",
             ctrl_signal.sequence_num);
      // 从发送缓冲区查找原包
      uint8_t original_data[PAYLOAD_SIZE];
      uint32_t original_timestamp;
      uint8_t original_target = ctrl_signal.target_id;

      if (!tx_queue_get_by_seq(&tx_ctrl_queue, ctrl_signal.acknowledged_seq,
                               original_data)) {
        printf("No cached signal found for acknowledged seq %d",
               ctrl_signal.acknowledged_seq);
        return 0;
      }
      return nak_retransmit_response(ctrl_signal.acknowledged_seq);
    
    } else {
      printf("Signal received (seq: %u), no need for response\r\n",
             ctrl_signal.sequence_num);
      return 1;
    }
  } else {
      printf("Signal received (seq: %u), no need for response\r\n",
             ctrl_signal.sequence_num);
      return 1;
    }

  // 未识别信号
  printf("Unrecognized control signal (flag: 0x%X, signal: 0x%X)\r\n",
         ctrl_signal.comm_flag, ctrl_signal.control_signal);
  //  send_ack(&current_seq, last_target_id, COMM_FLAG_ERROR, 0x00,
  //           "Unrecognized signal", PACKET_TYPE_CONTROL, FLAG_VALID_SIGNAL);
  return 0;
}

// 收到PSH控制信号后的使用三次握手的通用处理程序
uint8_t handshake_for_control_signal(const CtrlSignalTypedef *ctrl_signal,
                                     uint8_t ctrl_flag, const char *msg) {

  // 根据当前状态判断是第一次请求还是最终启动
  if (dev_state == DEV_STATE_ARMED) {
    // 第二阶段：最终启动命令
    printf("Final %s command confirmed.\r\n", msg);
    return 1;
  } else if (dev_state == DEV_STATE_IDLE || dev_state == DEV_STATE_PAUSED) {
    printf("1st %s signal received (seq: %u)\r\n", msg,
           ctrl_signal->sequence_num);
    send_ack(&current_seq, last_target_id, COMM_FLAG_SYN | COMM_FLAG_ACK,
             ctrl_flag, "2nd Handshake for control signal",
             ctrl_signal->packet_type, FLAG_VALID_SIGNAL);
    dev_state = DEV_STATE_WAIT_CONFIRM;
    return 0;
  } else {
    return -1;
  }
}

// 构造NAK，请求ESP32主机重传指定序列号的包
uint8_t nak_retransmit_request(uint32_t acknowledged_seq) {
  // 准备NAK Request数据
  memset((void *)&send_ctrl_packet, 0, sizeof(CtrlSignalTypedef));
  send_ctrl_packet.main_id = allocated_device_id;
  send_ctrl_packet.target_id = last_target_id;
  send_ctrl_packet.version_type = VERSION_TYPE;

  send_ctrl_packet.control_signal = CTRL_SIGNAL_SYNC;
  send_ctrl_packet.comm_flag = COMM_FLAG_TIMEOUT;
  send_ctrl_packet.timestamp = nowtime;
  send_ctrl_packet.sequence_num = current_seq; // 序列号
  send_ctrl_packet.acknowledged_seq = acknowledged_seq;

  // 填充单播地址（仅在地址已生成时）
  if (memcmp(local_unicast_addr, "\x00\x00\x00\x00\x00", 5) != 0) {
    memcpy((uint8_t *)send_ctrl_packet.unicast_addr, local_unicast_addr, 5);
  }

  // 使用随机退避避免冲突
  uint32_t random_delay = 6 * (rand() % 10) + 1; // 1-55ms随机延时，间隔6ms
  delay_ms(random_delay);

  nak_retry_count--;

  // 发送数据
  return send_ctrl_signal((CtrlSignalTypedef *)&send_ctrl_packet, "NAK Request",
                          PACKET_TYPE_NAK_RETRANSMIT_REQUEST,
                          FLAG_IS_RETRANSMIT);
}

uint8_t nak_retransmit_response(uint32_t acknowledged_seq) {
  // 取出发送队列中要求序号的包
  CtrlSignalTypedef *last_signal;
  if (!tx_queue_get_by_seq(&tx_ctrl_queue, acknowledged_seq,
                           (uint8_t *)last_signal)) {
    printf("No cached signal found for acknowledged seq %d", acknowledged_seq);
    return 0;
  }
  // 准备重传数据
  memcpy((void *)&send_ctrl_packet, last_signal, sizeof(CtrlSignalTypedef));

  // 使用随机退避避免冲突
  int random_delay = 6 * (rand() % 10) + 1; // 1-55ms随机延时，间隔6ms
  delay_ms(random_delay);

  // 发送数据
  return send_ctrl_signal((CtrlSignalTypedef *)&send_ctrl_packet,
                          "NAK Retransmit Response",
                          send_ctrl_packet.packet_type, FLAG_IS_RETRANSMIT);
}

uint8_t send_keepalive() {
  // 准备数据
  memset((void *)&send_ctrl_packet, 0, sizeof(CtrlSignalTypedef));
  send_ctrl_packet.main_id = allocated_device_id;
  send_ctrl_packet.target_id = last_target_id;
  send_ctrl_packet.version_type = VERSION_TYPE;
  send_ctrl_packet.control_signal = CTRL_SIGNAL_SYNC;
  send_ctrl_packet.comm_flag = COMM_FLAG_SYN;
  send_ctrl_packet.timestamp = nowtime;
  send_ctrl_packet.sequence_num = current_seq;
  send_ctrl_packet.sequence_num = current_seq + 1; // 序列号

  // 填充单播地址（仅在地址已生成时）
  if (memcmp(local_unicast_addr, "\x00\x00\x00\x00\x00", 5) != 0) {
    memcpy((uint8_t *)send_ctrl_packet.unicast_addr, local_unicast_addr, 5);
  }

  // 发送数据
  return send_ctrl_signal((CtrlSignalTypedef *)&send_ctrl_packet, "Keep-Alive",
                          PACKET_TYPE_KEEP_ALIVE, FLAG_VALID_SIGNAL);
}