# STM32 传感器从机 API 文档

## 概述

本文档描述了 STM32F103C8T6 传感器从机程序的通信协议和接口定义。该程序与 Si24R1 2.4GHz 无线模块和 ICM45686 9轴 IMU 传感器配合使用，通过无线通信与主机（ESP32）进行数据交换和控制交互。

**版本信息**
- 版本号：1.2.2
- 日期：2026年2月27日
- 协议版本：0x0101

## 功能介绍

### 核心功能

1. **设备配对与初始化**
   - 通过三次握手协议与主机建立连接
   - 自动生成设备 ID 和单播地址
   - 支持双地址监听（广播+单播）

2. **IMU 数据采集与传输**
   - 实时采集 ICM45686 传感器的原始数据（加速度计、陀螺仪）
   - 姿态角解算（偏航角、俯仰角、横滚角）
   - 数据包队列管理与重传机制

3. **设备控制**
   - 开始/停止/暂停/恢复录制
   - 紧急停止
   - 设备复位
   - 陀螺仪校准
   - 时间戳同步

4. **通信可靠性保障**
   - ACK/NAK 确认机制
   - 序列号管理
   - 校验和验证
   - 重传队列管理
   - 保活机制

5. **状态管理**
   - 设备状态机管理（空闲、录制、暂停等）
   - 超时处理
   - 错误恢复

### 通信架构

- **物理层**：Si24R1 2.4GHz 无线模块（通过 SPI 接口）
- **数据链路层**：自定义协议，支持 ACK/NAK、重传、三次握手
- **应用层**：控制信号和 IMU 数据包

## 接口定义

### 1. 控制信号数据结构

#### CtrlSignalTypedef

控制信号数据包结构，严格 32 字节，用于主机与从机之间的控制指令通信。

```c
typedef struct __attribute__((packed)) {
  // === 基础头部 (16字节) ===
  uint8_t main_id;       // 发送者ID
  uint8_t target_id;     // 目标ID
  uint16_t version_type; // 版本(高8位)+类型(低8位)
  uint32_t sequence_num; // 本包序列号
  uint32_t timestamp;    // 时间戳(微秒)

  // === 控制与标志 (4字节) ===
  uint8_t control_signal; // 控制命令位域
  uint8_t comm_flag;      // 通信标志位域
  uint8_t checksum;       // 校验和
  uint8_t alloc_id;       // 分配的设备ID

  // === 地址与重传 (12字节) ===
  uint8_t unicast_addr[5]; // 单播地址
  uint32_t acknowledged_seq; // ACK确认序列号
  uint8_t ttl;              // 生存时间，用于重传计数

  // === 扩展标志与预留 (2字节) ===
  uint8_t packet_type;    // 包类型
  uint8_t flags_extended; // 扩展标志位
  uint8_t reserved[4];    // 预留字段，填充0
} CtrlSignalTypedef;
```

**字段说明**

| 字段 | 类型 | 大小 | 说明 |
|------|------|------|------|
| main_id | uint8_t | 1字节 | 发送者设备 ID（0x01-0xFE） |
| target_id | uint8_t | 1字节 | 目标设备 ID，0xFF 表示广播 |
| version_type | uint16_t | 2字节 | 版本号，高8位为主版本，低8位为次版本 |
| sequence_num | uint32_t | 4字节 | 数据包序列号，单调递增 |
| timestamp | uint32_t | 4字节 | 时间戳（微秒），用于时间同步 |
| control_signal | uint8_t | 1字节 | 控制命令位域，见下方定义 |
| comm_flag | uint8_t | 1字节 | 通信标志位域，见下方定义 |
| checksum | uint8_t | 1字节 | 校验和（除 checksum 字段外所有字节的和的低8位） |
| alloc_id | uint8_t | 1字节 | 主机分配的设备 ID |
| unicast_addr | uint8_t[5] | 5字节 | 设备单播地址 |
| acknowledged_seq | uint32_t | 4字节 | ACK 确认的序列号 |
| ttl | uint8_t | 1字节 | 生存时间，初始值为 5，每次重传减1 |
| packet_type | uint8_t | 1字节 | 包类型，见下方定义 |
| flags_extended | uint8_t | 1字节 | 扩展标志位，见下方定义 |
| reserved | uint8_t[4] | 4字节 | 预留字段，必须填充 0x00 |

### 2. IMU 数据结构

#### IMU45686_DataTypedef

IMU 传感器数据包结构，32 字节，用于传输传感器原始数据和姿态角信息。

```c
typedef struct {
  // 1. 辅助字段（4字节）
  uint16_t pkt_seq;          // 数据包序号
  uint8_t  data_flag;        // 数据状态标志
  uint8_t  sensor_id;        // 传感器id

  // 2. 原始寄存器数据（12字节）
  int16_t  gyro[3];          // 陀螺仪数据
  int16_t  accel[3];         // 加速度计数据

  // 3. 解算后角度数据（12字节）
  float    pitch;            // 俯仰角
  float    roll;             // 横滚角
  float    yaw;              // 偏航角

  // 4. 时间戳（4字节）
  uint32_t timestamp;        // 系统时间
} IMU45686_DataTypedef;
```

**字段说明**

| 字段 | 类型 | 大小 | 说明 |
|------|------|------|------|
| pkt_seq | uint16_t | 2字节 | 数据包序列号 |
| data_flag | uint8_t | 1字节 | 数据有效性标志，见下方定义 |
| sensor_id | uint8_t | 1字节 | 传感器设备 ID |
| gyro[0-2] | int16_t | 2字节×3 | 陀螺仪数据（X/Y/Z轴），单位：mdps |
| accel[0-2] | int16_t | 2字节×3 | 加速度计数据（X/Y/Z轴），单位：mg |
| pitch | float | 4字节 | 俯仰角，单位：度 |
| roll | float | 4字节 | 横滚角，单位：度 |
| yaw | float | 4字节 | 偏航角，单位：度 |
| timestamp | uint32_t | 4字节 | 系统时间戳，单位：100微秒 |

## 常量声明

### 控制信号常量

控制信号位域定义，按优先级从高到低排列：

```c
#define CTRL_SIGNAL_EMERGENCY_STOP 0x80  // 紧急停止（最高优先级）
#define CTRL_SIGNAL_RESET          0x40  // 复位设备
#define CTRL_SIGNAL_STOP           0x20  // 停止录制
#define CTRL_SIGNAL_PAUSE          0x10  // 暂停录制
#define CTRL_SIGNAL_RESUME         0x08  // 恢复录制
#define CTRL_SIGNAL_START          0x04  // 开始录制
#define CTRL_SIGNAL_CALIBRATE      0x02  // 校准陀螺仪
#define CTRL_SIGNAL_SYNC           0x01  // 时间戳同步
```

### 通信标志常量

```c
#define COMM_FLAG_SYN      0x01  // 同步信号
#define COMM_FLAG_ACK      0x02  // 确认信号
#define COMM_FLAG_URG      0x04  // 紧急数据
#define COMM_FLAG_RST      0x08  // 重置连接
#define COMM_FLAG_FIN      0x10  // 结束连接
#define COMM_FLAG_PSH      0x20  // 推送数据
#define COMM_FLAG_TIMEOUT  0x40  // 超时
#define COMM_FLAG_ERROR    0x80  // 通信错误
```

### 包类型常量

```c
#define PACKET_TYPE_CONTROL                 0x01  // 正常控制信号
#define PACKET_TYPE_HANDSHAKES              0x02  // 三次握手包
#define PACKET_TYPE_NAK_RETRANSMIT_REQUEST  0x04  // NAK重传请求
#define PACKET_TYPE_NAK_RETRANSMIT_RESPONSE 0x08  // NAK重传响应
#define PACKET_TYPE_KEEP_ALIVE              0x10  // 保活包
#define PACKET_TYPE_INITIALIZE              0x20  // 初始化三次握手包
```

### 扩展标志常量

```c
#define FLAG_EXTENDED_EMPTY    0x00  // 无扩展数据
#define FLAG_VALID_SIGNAL      0x01  // 包含有效信号数据
#define FLAG_IS_RETRANSMIT     0x02  // 重传包
#define FLAG_BURST_MODE        0x04  // 突发模式
#define FLAG_ENCRYPTED         0x08  // 加密数据（预留）
```

### 数据标志常量

```c
#define ICM_RAW_DATA_VALID      0xF1  // 原始数据有效
#define ICM_YAWPITCHROLL_VALID  0xF2  // 角度数据有效
#define ICM_TIME_VALID          0xF4  // 时间戳有效
#define ICM_DATA_RESERVED       0xF8  // 保留标志
```

### 设备状态常量

```c
typedef enum {
  DEV_STATE_NOT_INITIALIZED = 0,  // 未配对
  DEV_STATE_IDLE = 1,             // 空闲（已配对）
  DEV_STATE_HANDSHAKE = 2,        // SYN三次握手阶段
  DEV_STATE_WAIT_CONFIRM = 3,     // 等待主控二次确认
  DEV_STATE_RECORDING = 4,        // 录制中
  DEV_STATE_PAUSED = 5,           // 暂停状态
  DEV_STATE_ARMED = 6,            // 准备就绪
} DeviceState;
```

### NAK 状态常量

```c
typedef enum {
  NAK_STATUS_IDLE = 0,     // 无NAK等待
  NAK_STATUS_WAITING = 1,  // 正在等待重传
  NAK_STATUS_SUCCESS = 2,  // 重传成功
  NAK_STATUS_FAILED = 3,   // 重传失败
} NakStatus;
```

### 其他常量

```c
#define VERSION_TYPE          0x0101  // 协议版本
#define TARGET_BROADCAST      0xFF    // 广播地址
#define PAYLOAD_SIZE          32      // 数据包大小
#define RESERVED_SIZE         4       // 预留字段大小
#define RX_QUEUE_SIZE         15      // 接收队列大小
#define TX_QUEUE_SIZE         32      // 发送队列大小
#define NAK_MAX_RETRY_COUNT   4       // NAK最大重试次数
```

## 协议流程

### 设备配对流程（三次握手）

1. **主机 → 从机（SYN）**
   - `comm_flag`: COMM_FLAG_SYN
   - `packet_type`: PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE
   - `control_signal`: CTRL_SIGNAL_START
   - 从机响应：生成随机设备 ID 和单播地址，启用双地址监听

2. **从机 → 主机（ACK+SYN）**
   - `comm_flag`: COMM_FLAG_ACK | COMM_FLAG_SYN
   - `packet_type`: PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE
   - `control_signal`: CTRL_SIGNAL_START
   - 携带单播地址

3. **主机 → 从机（ACK）**
   - `comm_flag`: COMM_FLAG_ACK
   - `packet_type`: PACKET_TYPE_HANDSHAKES | PACKET_TYPE_INITIALIZE
   - `control_signal`: CTRL_SIGNAL_START
   - 携带主机分配的设备 ID（alloc_id）
   - 配对完成，设备进入空闲状态

### 数据录制控制流程（三次握手）

1. **主机 → 从机（PSH）**
   - `comm_flag`: COMM_FLAG_PSH
   - `packet_type`: PACKET_TYPE_CONTROL
   - `control_signal`: CTRL_SIGNAL_START / CTRL_SIGNAL_RESUME
   - 从机响应：发送二次握手（ACK+SYN）

2. **从机 → 主机（ACK+SYN）**
   - `comm_flag`: COMM_FLAG_ACK | COMM_FLAG_SYN
   - `packet_type`: PACKET_TYPE_CONTROL
   - 设备进入等待确认状态

3. **主机 → 从机（ACK）**
   - `comm_flag`: COMM_FLAG_ACK
   - `packet_type`: PACKET_TYPE_CONTROL
   - 设备进入 ARMED 状态，准备执行命令

4. **设备执行命令**
   - 启动或恢复录制

### 重传机制

当从机检测到数据包丢失时：

1. **从机 → 主机（NAK Request）**
   - `comm_flag`: COMM_FLAG_TIMEOUT
   - `packet_type`: PACKET_TYPE_NAK_RETRANSMIT_REQUEST
   - `acknowledged_seq`: 期望重传的序列号

2. **主机 → 从机（NAK Response）**
   - `packet_type`: PACKET_TYPE_NAK_RETRANSMIT_RESPONSE
   - `flags_extended`: FLAG_IS_RETRANSMIT
   - 重传原始数据包

## 依赖模块

本程序依赖以下硬件和软件模块：

- **Si24R1**：2.4GHz 无线收发模块，通过 SPI 接口通信
- **ICM45686**：9轴 IMU 传感器，提供加速度计、陀螺仪数据
- **SPI 驱动**：用于与 Si24R1 和 ICM45686 通信
- **USART 驱动**：用于调试输出
- **GPIO 驱动**：用于控制 Si24R1 的引脚
- **定时器（TIM3）**：提供系统时间基准（100微秒）
- **ICM45686 驱动**：提供传感器初始化、数据读取、姿态解算等功能
- **延时函数**：提供毫秒级和微秒级延时

## 注意事项

1. **校验和验证**：所有控制信号包必须通过校验和验证，否则将被拒绝
2. **版本匹配**：数据包版本号的高8位必须与设备版本号匹配
3. **序列号管理**：序列号必须单调递增，用于检测丢包
4. **超时处理**：设备在空闲状态下每 30 秒发送一次保活包
5. **队列管理**：发送队列满时会自动移除最旧的数据包
6. **中断处理**：发送数据时会禁用 EXTI0 中断以避免 SPI 冲突
7. **时间同步**：时间戳单位为微秒，本地时间单位为 100 微秒