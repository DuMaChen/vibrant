#ifndef _COMM_TYPEDEF_HPP_
#define _COMM_TYPEDEF_HPP_

#include <stdint.h>

#define CONTROLLER_ID 0xFE

#define VERSION_TYPE 0x0100 // 版本号: 主控版本号为1.0.0，低8位为信号类型

#define CTRL_SIGNAL_LEN 64

#define TARGET_BROADCAST 0xff // 广播地址

#define COMM_FLAG_SYN 0x01     // 同步
#define COMM_FLAG_ACK 0x02     // 确认
#define COMM_FLAG_URG 0x04     // 紧急数据
#define COMM_FLAG_RST 0x08     // 重置连接
#define COMM_FLAG_FIN 0x10     // 结束连接
#define COMM_FLAG_PSH 0x20     // 推送
#define COMM_FLAG_TIMEOUT 0x40 // 超时
#define COMM_FLAG_ERROR 0x80   // 错误

// 控制信号类型，按小端序优先级从高到低
#define CTRL_SIGNAL_EMERGENCY_STOP 0x80 // 紧急停止
#define CTRL_SIGNAL_RESET 0x40          // 复位
#define CTRL_SIGNAL_STOP 0x20           // 停止录制
#define CTRL_SIGNAL_PAUSE 0x10          // 暂停录制
#define CTRL_SIGNAL_RESUME 0x08         // 恢复录制
#define CTRL_SIGNAL_START 0x04          // 开始
#define CTRL_SIGNAL_CALIBRATE 0x02 // 校准ICM陀螺仪，仅在PAUSE、STOP状态下有效
#define CTRL_SIGNAL_SYNC 0x01      // 时间戳同步

#define RESERVED_SIZE 11

#define ICM_RAW_DATA_VALID 0xF1     // 原始数据有效数据标志
#define ICM_YAWPITCHROLL_VALID 0xF2 // 解算后角度数据有效数据标志
#define ICM_TIME_VALID 0xF4         // 时间戳有效数据标志
#define ICM_DATA_RESERVED 0xF8      // 保留标志

// 控制信号数据结构（32字节）
typedef struct {
  // 上位机ID (0-255)
  // 注: 上位机ID中0xfe唯一确定发送者为主控
  uint8_t main_id;
  uint8_t target_id; // 目标ID (0-255)
  // 版本号(高8位)+信号类型(低8位)（2字节）→ 累计4字节
  // 版本号: 主控版本号，本机的主控版本号见之前定义
  uint16_t version_type;
  uint32_t sequence_num; // 序列号 (0-4294967295)
  uint32_t timestamp;    // 时间戳 (单位: 微秒)
  // 控制信号:
  // 0x80: 紧急停止
  // 0x40: 复位
  // 0x20: 停止录制
  // 0x10: 暂停录制
  // 0x08: 恢复录制
  // 0x04: 开始
  // 0x02: 校准ICM陀螺仪，仅在PAUSE、STOP状态下有效
  // 0x01: 时间戳同步
  uint8_t control_signal = 0x00;
  // 通信标志，仿照TCP:
  // 0x01: SYN同步
  // 0x02: ACK确认
  // 0x04: URG紧急数据
  // 0x08: RST重置连接
  // 0x10: FIN结束连接
  // 0x20: PSH推送
  // 0x40: TIMEOUT超时
  // 0x80: Reserved保留
  uint8_t comm_flag = 0x00;
  uint8_t checksum = 0x00; // 校验和: 前31字节累加和低8位
  uint8_t alloc_id;
  uint8_t unicast_addr
      [5]; // 协商的单播接收地址(5字节，如{0x34,0x43,0x10,0x10,0x00})
  uint8_t reserved[RESERVED_SIZE]; // 预留字段，填充0
} CtrlSignalTypedef;

// --------------------------
// 六轴数据结构（总大小：32字节）--------------------------
typedef struct {
  // 1. 辅助字段（4字节）
  uint16_t pkt_seq;  // 数据包序号
  uint8_t data_flag; // 数据状态标志
  uint8_t sensor_id; // 传感器id

  // 2. 原始寄存器数据（12字节）
  int16_t gyro[3];  // 陀螺仪数据
  int16_t accel[3]; // 加速度计数据

  // 3. 解算后角度数据（12字节）
  float pitch; // 俯仰角
  float roll;  // 横滚角
  float yaw;   // 偏航角

  // 4. 时间戳（4字节）
  uint32_t timestamp; // 系统时间

} IMU45686_DataTypedef;

// 控制信号队列配置
#define CTRL_QUEUE_SIZE 16 // 队列最大容量
typedef struct {
  CtrlSignalTypedef buffer[CTRL_QUEUE_SIZE];
  volatile uint8_t head;  // 队头索引
  volatile uint8_t tail;  // 队尾索引
  volatile uint8_t count; // 当前元素数量
} CtrlQueue;

#define CACHE_SIZE 24  // 每个设备缓存的数据包数量
#define SEQ_DIFF_THRESHOLD 2  // 序号差阈值
#define MAX_DEVICES 10

void ctrl_queue_init(CtrlQueue *queue);
bool ctrl_queue_enqueue(CtrlQueue *queue, const CtrlSignalTypedef *signal);
bool ctrl_queue_dequeue(CtrlQueue *queue, CtrlSignalTypedef *signal);

uint8_t calc_checksum(const CtrlSignalTypedef *signal);

uint8_t send_ctrl_signal(CtrlSignalTypedef *ctrl_signal, const char *extra_info,
                         uint8_t *unicast_addr);
uint8_t boot_sensors(void);
uint8_t reset_sensors(void);
uint8_t start_recoring(void);
uint8_t stop_recoring(void);
uint8_t pause_recording(void);
uint8_t resume_recording(void);
uint8_t calibrate_icm(void);
uint8_t emergency_stop(void);
uint8_t analyze_ble_ctrl(uint8_t *ack_data);
uint8_t send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal,
                     uint32_t sequence_num, uint32_t timestamp, uint8_t optional_alloc_id);
uint8_t analyze_ack_from_sensor(uint8_t *ack_data);
uint8_t listening_ack_from_sensor(uint8_t expected_seq_num,
                                  uint8_t expected_comm_flag = 0x00,
                                  uint8_t expected_ctrl_signal = 0x00,
                                  uint32_t timeout_ms = 2000,
                                  void (*callback)() = nullptr);
void sensor_task(void *param);
bool check_device_cache_has_seq(uint8_t device_idx, uint16_t target_seq);
bool get_data_from_cache(uint8_t device_idx, uint16_t target_seq, uint8_t *out_data);

#endif // _COMM_TYPEDEF_HPP_