# ESP32-S3 主控制器开发文档

## 概述

本项目是基于 ESP32-S3 微控制器和 Si24R1 2.4GHz 无线模块的主控系统，用于 Vibrant Motion 运动传感器矩阵的协调控制。系统通过无线通信与多个 STM32 从机（传感器节点）进行通信，并通过 BLE 与上位机（手机/PC）进行数据交互。

**版本信息：**
- 当前版本：1.2.2 (2025-02-27)
- 控制器ID：0xFE
- 协议版本：0x0101

**硬件配置：**
- 主控芯片：ESP32-S3
- 无线模块：Si24R1（兼容 nRF24L01+）
- 通信频段：2.4GHz，频道40
- 通信速率：2Mbps
- 载荷大小：32字节

---

## 功能介绍

### 核心功能

1. **传感器网络管理**
   - 自动发现和连接 STM32 从机
   - 三次握手建立可靠连接
   - 动态分配设备ID
   - 设备状态监控

2. **数据采集与同步**
   - 接收 IMU 传感器数据（陀螺仪、加速度计）
   - 接收解算后的角度数据（Pitch、Roll、Yaw）
   - 数据包缓存机制（24包缓存）
   - 序列号同步与追赶机制

3. **控制信号发送**
   - 紧急停止
   - 系统复位
   - 开始/停止/暂停/恢复录制
   - ICM 陀螺仪校准
   - 时间戳同步

4. **可靠通信机制**
   - ACK 确认机制
   - NAK 重传机制
   - 三次握手协议
   - 校验和验证
   - TTL 生存时间管理

5. **BLE 通信**
   - 与上位机双向通信
   - 实时数据上传
   - 接收控制指令
   - 线程安全的数据传输

6. **多任务调度**
   - FreeRTOS 实时操作系统
   - ACK 处理任务
   - NAK 处理任务
   - 传感器启动任务
   - 互斥锁保护共享资源

---

## API接口介绍

### 基础数据结构

#### CtrlSignalTypedef - 控制信号结构

```c
typedef struct __attribute__((packed)) {
  // === 基础头部 (16字节) ===
  uint8_t main_id;       // 发送者ID
  uint8_t target_id;     // 目标ID (0xFF为广播)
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
  uint8_t ttl;              // 生存时间，最大重传次数

  // === 扩展标志与预留 (2字节) ===
  uint8_t packet_type;      // 包类型
  uint8_t flags_extended;   // 扩展标记位
  uint8_t reserved[4];      // 预留字段
} CtrlSignalTypedef;
```

**大小：** 32 字节

#### IMU45686_DataTypedef - IMU数据结构

```c
typedef struct {
  // 辅助字段（4字节）
  uint16_t pkt_seq;  // 数据包序号
  uint8_t data_flag; // 数据状态标志
  uint8_t sensor_id; // 传感器ID

  // 原始寄存器数据（12字节）
  int16_t gyro[3];  // 陀螺仪数据 [x, y, z]
  int16_t accel[3]; // 加速度计数据 [x, y, z]

  // 解算后角度数据（12字节）
  float pitch; // 俯仰角
  float roll;  // 横滚角
  float yaw;   // 偏航角

  // 时间戳（4字节）
  uint32_t timestamp; // 系统时间
} IMU45686_DataTypedef;
```

**大小：** 32 字节

---

## API 接口文档

### 1. 传感器控制接口

#### 1.1 启动传感器

**接口名称：** `boot_sensors()`

**功能描述：** 通过三次握手自动发现并唤醒周围的 STM32 从机

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- 说明：成功连接的从机数量

**通信流程：**
1. ESP32 广播 SYN 信号（第一次握手）
2. STM32 响应 ACK+SYN（第二次握手，携带单播地址）
3. ESP32 发送 ACK（第三次握手，分配设备ID）

**示例：**
```c
uint8_t device_count = boot_sensors();
// 返回值：成功连接的从机数量
```

---

#### 1.2 复位传感器

**接口名称：** `reset_sensors()`

**功能描述：** 广播复位信号，重置所有连接的传感器

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：失败

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_RESET` (0x40)
- `comm_flag`：`COMM_FLAG_RST` (0x08)
- `packet_type`：`PACKET_TYPE_CONTROL` (0x01)

**示例：**
```c
if (reset_sensors() == 0) {
    safe_println("Reset successful");
}
```

---

#### 1.3 开始录制

**接口名称：** `start_recoring()`

**功能描述：** 使用三次握手协议启动所有传感器的数据录制

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功（所有设备响应）
- `1`：失败（部分设备超时）

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_START` (0x04)
- `comm_flag`：`COMM_FLAG_PSH` (0x20)
- `packet_type`：`PACKET_TYPE_CONTROL | PACKET_TYPE_HANDSHAKES`

**超时设置：**
- 单设备超时：400ms
- 总超时：1200ms

**示例：**
```c
if (start_recoring() == 0) {
    safe_println("Recording started successfully");
}
```

---

#### 1.4 停止录制

**接口名称：** `stop_recoring()`

**功能描述：** 广播停止信号，停止所有传感器的数据录制

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：失败

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_STOP` (0x20)
- `comm_flag`：`COMM_FLAG_PSH` (0x20)
- `packet_type`：`PACKET_TYPE_CONTROL` (0x01)

**示例：**
```c
if (stop_recoring() == 0) {
    safe_println("Recording stopped");
}
```

---

#### 1.5 暂停录制

**接口名称：** `pause_recording()`

**功能描述：** 暂停所有传感器的数据录制

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：失败

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_PAUSE` (0x10)
- `comm_flag`：`COMM_FLAG_PSH` (0x20)
- `packet_type`：`PACKET_TYPE_CONTROL` (0x01)

**示例：**
```c
if (pause_recording() == 0) {
    safe_println("Recording paused");
}
```

---

#### 1.6 恢复录制

**接口名称：** `resume_recording()`

**功能描述：** 使用三次握手协议恢复所有传感器的数据录制

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：失败

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_RESUME` (0x08)
- `comm_flag`：`COMM_FLAG_PSH` (0x20)
- `packet_type`：`PACKET_TYPE_CONTROL | PACKET_TYPE_HANDSHAKES`

**示例：**
```c
if (resume_recording() == 0) {
    safe_println("Recording resumed");
}
```

---

#### 1.7 校准 ICM 陀螺仪

**接口名称：** `calibrate_icm()`

**功能描述：** 校准 ICM 陀螺仪（仅在 PAUSE 或 STOP 状态下有效）

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：失败

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_CALIBRATE` (0x02)
- `comm_flag`：`0x00`
- `packet_type`：`PACKET_TYPE_CONTROL` (0x01)

**限制条件：**
- 仅在 PAUSE 或 STOP 状态下有效

**示例：**
```c
if (calibrate_icm() == 0) {
    safe_println("ICM calibration completed");
}
```

---

#### 1.8 紧急停止

**接口名称：** `emergency_stop()`

**功能描述：** 立即停止所有传感器操作（最高优先级）

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：失败

**控制信号：**
- `control_signal`：`CTRL_SIGNAL_EMERGENCY_STOP` (0x80)
- `comm_flag`：`COMM_FLAG_RST` (0x08)
- `packet_type`：`PACKET_TYPE_CONTROL` (0x01)

**优先级：** 最高（0x80）

**示例：**
```c
if (emergency_stop() == 0) {
    safe_println("Emergency stop executed");
}
```

---

### 2. 数据管理接口

#### 2.1 添加设备

**接口名称：** `add_device(uint8_t device_id)`

**功能描述：** 添加新设备到设备列表并初始化缓存

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_id | uint8_t | 设备ID |

**返回值：** 无

**副作用：**
- 初始化设备数据缓存（24包）
- 初始化序列号缓存
- 初始化单播地址

**示例：**
```c
add_device(0x01);  // 添加设备ID为1的设备
```

---

#### 2.2 查找设备索引

**接口名称：** `find_device_index(uint8_t device_id)`

**功能描述：** 根据设备ID查找其在设备列表中的索引

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_id | uint8_t | 设备ID |

**返回值：**
- 类型：`int`
- `>= 0`：设备索引
- `-1`：设备未找到

**示例：**
```c
int idx = find_device_index(0x01);
if (idx != -1) {
    safe_println("Device found at index %d", idx);
}
```

---

#### 2.3 更新设备数据

**接口名称：** `update_device_data(uint8_t device_id, uint16_t seq, uint8_t* data)`

**功能描述：** 更新设备的最新数据并缓存到数据包缓存

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_id | uint8_t | 设备ID |
| seq | uint16_t | 序列号 |
| data | uint8_t* | 数据指针（32字节） |

**返回值：** 无

**缓存策略：**
- 循环覆盖旧数据
- 最大缓存24包

**示例：**
```c
uint8_t data[32] = { /* 数据 */ };
update_device_data(0x01, 100, data);
```

---

#### 2.4 检查缓存中是否有指定序列号

**接口名称：** `check_device_cache_has_seq(uint8_t device_idx, uint16_t target_seq)`

**功能描述：** 检查设备缓存中是否包含目标序列号的数据

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_idx | uint8_t | 设备索引 |
| target_seq | uint16_t | 目标序列号 |

**返回值：**
- 类型：`bool`
- `true`：缓存中存在
- `false`：缓存中不存在

**示例：**
```c
if (check_device_cache_has_seq(0, 100)) {
    safe_println("Data with seq 100 found in cache");
}
```

---

#### 2.5 从缓存获取数据

**接口名称：** `get_data_from_cache(uint8_t device_idx, uint16_t target_seq, uint8_t* out_data)`

**功能描述：** 从设备缓存中获取指定序列号的数据

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_idx | uint8_t | 设备索引 |
| target_seq | uint16_t | 目标序列号 |
| out_data | uint8_t* | 输出数据缓冲区（32字节） |

**返回值：**
- 类型：`bool`
- `true`：成功获取
- `false`：数据不存在

**示例：**
```c
uint8_t data[32];
if (get_data_from_cache(0, 100, data)) {
    // 处理数据
}
```

---

### 3. 通信接口

#### 3.1 发送控制信号

**接口名称：** `send_ctrl_signal(CtrlSignalTypedef* ctrl_signal, const char* extra_info, uint8_t packet_type, uint8_t flags_extended, uint8_t* unicast_addr)`

**功能描述：** 发送控制信号，支持单播/广播模式

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| ctrl_signal | CtrlSignalTypedef* | 控制信号结构体指针 |
| extra_info | const char* | 调试信息字符串 |
| packet_type | uint8_t | 包类型（默认：PACKET_TYPE_CONTROL） |
| flags_extended | uint8_t | 扩展标志（默认：FLAG_EXTENDED_EMPTY） |
| unicast_addr | uint8_t* | 单播地址（NULL为广播） |

**返回值：**
- 类型：`uint8_t`
- `0`：发送成功
- `1`：发送失败

**自动处理：**
- 计算校验和
- 设置TTL（默认5）
- 存入发送缓冲区（用于重传）
- 切换发送模式（单播/广播）
- 等待发送完成

**示例：**
```c
CtrlSignalTypedef signal;
memset(&signal, 0, sizeof(signal));
signal.main_id = CONTROLLER_ID;
signal.target_id = TARGET_BROADCAST;
signal.control_signal = CTRL_SIGNAL_START;
signal.sequence_num = current_seq;
signal.timestamp = micros();

uint8_t result = send_ctrl_signal(&signal, "START signal", 
                                  PACKET_TYPE_CONTROL, 
                                  FLAG_VALID_SIGNAL, 
                                  NULL);
```

---

#### 3.2 使用三次握手发送控制信号

**接口名称：** `control_signal_with_handshakes_send(CtrlSignalTypedef* ctrl_signal, const char* msg)`

**功能描述：** 使用三次握手协议发送控制信号

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| ctrl_signal | CtrlSignalTypedef* | 控制信号结构体指针 |
| msg | const char* | 消息描述 |

**返回值：**
- 类型：`uint8_t`
- `0`：成功（所有设备响应）
- `1`：失败（部分设备超时）

**流程：**
1. 广播第一次握手
2. 为每个设备注册ACK等待
3. 等待所有设备完成三次握手
4. 发送最终命令（单播）

**超时设置：**
- 单设备超时：400ms
- 总超时：1200ms

**示例：**
```c
CtrlSignalTypedef signal;
memset(&signal, 0, sizeof(signal));
signal.main_id = CONTROLLER_ID;
signal.target_id = TARGET_BROADCAST;
signal.control_signal = CTRL_SIGNAL_START;
signal.comm_flag = COMM_FLAG_PSH;
signal.sequence_num = current_seq;
signal.timestamp = micros();

uint8_t result = control_signal_with_handshakes_send(&signal, "START");
```

---

#### 3.3 普通控制信号发送

**接口名称：** `control_signal_send(CtrlSignalTypedef* ctrl_signal, const char* msg)`

**功能描述：** 不使用三次握手的控制信号发送

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| ctrl_signal | CtrlSignalTypedef* | 控制信号结构体指针 |
| msg | const char* | 消息描述 |

**返回值：**
- 类型：`uint8_t`
- `0`：成功（所有设备响应）
- `1`：失败（部分设备超时）

**超时设置：**
- 单设备超时：1200ms
- 总超时：1000ms

**示例：**
```c
CtrlSignalTypedef signal;
memset(&signal, 0, sizeof(signal));
signal.main_id = CONTROLLER_ID;
signal.target_id = TARGET_BROADCAST;
signal.control_signal = CTRL_SIGNAL_STOP;
signal.comm_flag = COMM_FLAG_PSH;
signal.sequence_num = current_seq;
signal.timestamp = micros();

uint8_t result = control_signal_send(&signal, "STOP");
```

---

### 4. BLE 接口

#### 4.1 解析 BLE 控制信号

**接口名称：** `analyze_ble_ctrl(uint8_t* ack_data)`

**功能描述：** 解析来自 BLE 的控制信号并执行相应操作

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| ack_data | uint8_t* | 接收到的数据指针（32字节） |

**返回值：**
- 类型：`uint8_t`
- `0`：成功
- `1`：校验和错误
- `2`：目标ID错误
- `3`：控制信号无效
- `4`：通信标志无效

**验证流程：**
1. 校验和验证
2. 目标ID验证
3. 控制信号合法性验证
4. 通信标志合法性验证

**支持的控制信号：**
- `CTRL_SIGNAL_EMERGENCY_STOP`：紧急停止
- `CTRL_SIGNAL_RESET`：系统复位
- `CTRL_SIGNAL_STOP`：停止录制
- `CTRL_SIGNAL_PAUSE`：暂停录制
- `CTRL_SIGNAL_RESUME`：恢复录制
- `CTRL_SIGNAL_START`：开始录制
- `CTRL_SIGNAL_CALIBRATE`：校准陀螺仪
- `CTRL_SIGNAL_SYNC`：时间戳同步

**示例：**
```c
uint8_t ble_data[32];
// 从BLE接收数据...
uint8_t result = analyze_ble_ctrl(ble_data);
if (result == 0) {
    safe_println("BLE control signal processed successfully");
}
```

---

#### 4.2 发送 BLE ACK

**接口名称：** `send_ble_ack(uint8_t target_id, uint8_t comm_flag, uint8_t ctrl_signal, uint32_t sequence_num, uint32_t timestamp, uint8_t optional_alloc_id)`

**功能描述：** 通过 BLE 发送 ACK 确认

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| target_id | uint8_t | 目标ID |
| comm_flag | uint8_t | 通信标志 |
| ctrl_signal | uint8_t | 控制信号 |
| sequence_num | uint32_t | 序列号 |
| timestamp | uint32_t | 时间戳 |
| optional_alloc_id | uint8_t | 可选分配ID（默认：0x00） |

**返回值：**
- 类型：`uint8_t`
- `1`：成功

**示例：**
```c
send_ble_ack(CONTROLLER_ID, COMM_FLAG_ACK, CTRL_SIGNAL_START, 
             current_seq, micros());
```

---

### 5. ACK 管理接口

#### 5.1 注册 ACK 等待

**接口名称：** `register_ack_waiter(uint8_t device_idx, uint8_t expected_seq, uint8_t expected_comm_flag, uint8_t expected_ctrl_signal, uint32_t timeout_ms, void (*callback)(), bool use_handshake, EventGroupHandle_t event_group, EventBits_t event_bit)`

**功能描述：** 注册一个 ACK 等待条件（非阻塞，支持事件组同步）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_idx | uint8_t | 设备索引（0-MAX_DEVICES-1） |
| expected_seq | uint8_t | 期望的序列号 |
| expected_comm_flag | uint8_t | 期望的通信标志 |
| expected_ctrl_signal | uint8_t | 期望的控制信号 |
| timeout_ms | uint32_t | 超时时间（毫秒） |
| callback | void (*)() | 收到ACK时的回调函数 |
| use_handshake | bool | 是否处理三次握手 |
| event_group | EventGroupHandle_t | 事件组句柄 |
| event_bit | EventBits_t | 该设备对应的事件位 |

**返回值：**
- 类型：`bool`
- `true`：注册成功
- `false`：注册失败（设备正忙或索引无效）

**示例：**
```c
EventGroupHandle_t event_group = xEventGroupCreate();
EventBits_t event_bit = (1 << 0);  // 设备0对应bit 0

bool success = register_ack_waiter(
    0,                              // 设备索引
    expected_seq,                   // 期望序列号
    COMM_FLAG_ACK,                  // 期望ACK标志
    ctrl_signal,                    // 期望控制信号
    1200,                           // 超时时间
    []() { safe_println("ACK received"); },  // 回调
    false,                          // 不使用三次握手
    event_group,                    // 事件组
    event_bit                       // 事件位
);
```

---

#### 5.2 取消 ACK 等待

**接口名称：** `cancel_ack_waiter(uint8_t device_idx)`

**功能描述：** 取消指定设备的 ACK 等待

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| device_idx | uint8_t | 设备索引 |

**返回值：** 无

**示例：**
```c
cancel_ack_waiter(0);  // 取消设备0的ACK等待
```

---

#### 5.3 等待所有 ACK

**接口名称：** `wait_for_all_acks(EventGroupHandle_t event_group, uint8_t expected_device_count, uint32_t timeout_ms)`

**功能描述：** 同步等待所有设备的 ACK 完成

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| event_group | EventGroupHandle_t | 事件组句柄 |
| expected_device_count | uint8_t | 期望的设备数量 |
| timeout_ms | uint32_t | 最大等待时间（毫秒） |

**返回值：**
- 类型：`AckWaitResult`
- 结构体定义：
  ```c
  typedef struct {
      uint8_t success_count;  // 成功完成三次握手的设备数
      uint8_t timeout_count;  // 超时的设备数
      uint32_t elapsed_ms;    // 实际耗时
  } AckWaitResult;
  ```

**示例：**
```c
AckWaitResult result = wait_for_all_acks(event_group, device_count, 1000);
safe_println("Success: %d, Timeout: %d, Elapsed: %d ms",
             result.success_count, result.timeout_count, result.elapsed_ms);
```

---

### 6. 队列管理接口

#### 6.1 初始化控制队列

**接口名称：** `ctrl_queue_init(CtrlQueue* queue)`

**功能描述：** 初始化控制信号队列

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| queue | CtrlQueue* | 队列指针 |

**返回值：** 无

**队列容量：** 16 个元素

**示例：**
```c
CtrlQueue queue;
ctrl_queue_init(&queue);
```

---

#### 6.2 入队

**接口名称：** `ctrl_queue_enqueue(CtrlQueue* queue, const CtrlSignalTypedef* signal)`

**功能描述：** 非阻塞入队（队列满则丢弃）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| queue | CtrlQueue* | 队列指针 |
| signal | const CtrlSignalTypedef* | 控制信号指针 |

**返回值：**
- 类型：`bool`
- `true`：入队成功
- `false`：队列满，丢弃

**特性：**
- 线程安全（使用中断保护）
- 非阻塞操作

**示例：**
```c
CtrlSignalTypedef signal;
// 填充signal...
bool success = ctrl_queue_enqueue(&queue, &signal);
```

---

#### 6.3 出队

**接口名称：** `ctrl_queue_dequeue(CtrlQueue* queue, CtrlSignalTypedef* signal)`

**功能描述：** 非阻塞出队（队列为空则返回false）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| queue | CtrlQueue* | 队列指针 |
| signal | CtrlSignalTypedef* | 输出信号指针 |

**返回值：**
- 类型：`bool`
- `true`：出队成功
- `false`：队列为空

**特性：**
- 线程安全（使用中断保护）
- 非阻塞操作

**示例：**
```c
CtrlSignalTypedef signal;
if (ctrl_queue_dequeue(&queue, &signal)) {
    // 处理signal
}
```

---

### 7. 发送缓冲区接口

#### 7.1 初始化发送队列

**接口名称：** `tx_queue_init(TxQueue* q)`

**功能描述：** 初始化发送缓冲区队列

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| q | TxQueue* | 队列指针 |

**返回值：** 无

**队列容量：** 32 个元素

**示例：**
```c
TxQueue tx_queue;
tx_queue_init(&tx_queue);
```

---

#### 7.2 添加到发送队列

**接口名称：** `tx_queue_put(TxQueue* q, const uint8_t* data, uint32_t seq, uint32_t timestamp, uint8_t target_id)`

**功能描述：** 添加数据到发送队列（用于NAK重传）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| q | TxQueue* | 队列指针 |
| data | const uint8_t* | 数据指针（32字节） |
| seq | uint32_t | 序列号 |
| timestamp | uint32_t | 时间戳 |
| target_id | uint8_t | 目标设备ID |

**返回值：**
- 类型：`bool`
- `true`：添加成功
- `false`：队列已满，移除最旧数据后添加

**示例：**
```c
uint8_t data[32] = { /* 数据 */ };
tx_queue_put(&tx_queue, data, seq, micros(), target_id);
```

---

#### 7.3 根据序列号获取数据

**接口名称：** `tx_queue_get_by_seq(TxQueue* q, uint32_t seq, uint8_t* out_data, uint32_t* out_timestamp, uint8_t* out_target_id)`

**功能描述：** 根据序列号从发送队列获取数据（用于重传）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| q | TxQueue* | 队列指针 |
| seq | uint32_t | 目标序列号 |
| out_data | uint8_t* | 输出数据缓冲区（32字节） |
| out_timestamp | uint32_t* | 输出时间戳（可为NULL） |
| out_target_id | uint8_t* | 输出目标ID（可为NULL） |

**返回值：**
- 类型：`bool`
- `true`：找到数据
- `false`：未找到数据

**示例：**
```c
uint8_t data[32];
uint32_t timestamp;
uint8_t target_id;
if (tx_queue_get_by_seq(&tx_queue, seq, data, &timestamp, &target_id)) {
    // 重传数据
}
```

---

### 8. Si24R1 无线模块接口

#### 8.1 读取寄存器

**接口名称：** `SI24R1_Read_Reg(uint8_t reg)`

**功能描述：** 读取 Si24R1 寄存器

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| reg | uint8_t | 寄存器地址 |

**返回值：**
- 类型：`uint8_t`
- 寄存器值

**示例：**
```c
uint8_t status = SI24R1_Read_Reg(STATUS);
```

---

#### 8.2 写入寄存器

**接口名称：** `SI24R1_Write_Reg(uint8_t reg, uint8_t value)`

**功能描述：** 写入 Si24R1 寄存器

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| reg | uint8_t | 寄存器地址 |
| value | uint8_t | 写入值 |

**返回值：**
- 类型：`uint8_t`
- 状态寄存器值

**示例：**
```c
SI24R1_Write_Reg(W_REGISTER | CONFIG, 0x0F);
```

---

#### 8.3 读取数据缓冲区

**接口名称：** `SI24R1_Read_Buf(uint8_t reg, uint8_t* pBuf, uint8_t len)`

**功能描述：** 读取 Si24R1 数据缓冲区

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| reg | uint8_t | 寄存器地址 |
| pBuf | uint8_t* | 输出缓冲区 |
| len | uint8_t | 读取长度 |

**返回值：**
- 类型：`uint8_t`
- 状态寄存器值

**示例：**
```c
uint8_t buffer[32];
SI24R1_Read_Buf(R_RX_PAYLOAD, buffer, 32);
```

---

#### 8.4 写入数据缓冲区

**接口名称：** `SI24R1_Write_Buf(uint8_t reg, uint8_t* pBuf, uint8_t len)`

**功能描述：** 写入 Si24R1 数据缓冲区

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| reg | uint8_t | 寄存器地址 |
| pBuf | uint8_t* | 输入缓冲区 |
| len | uint8_t | 写入长度 |

**返回值：**
- 类型：`uint8_t`
- 状态寄存器值

**示例：**
```c
uint8_t buffer[32] = { /* 数据 */ };
SI24R1_Write_Buf(W_TX_PAYLOAD, buffer, 32);
```

---

#### 8.5 配置 Si24R1

**接口名称：** `SI24R1_Config(void)`

**功能描述：** 配置 Si24R1 无线模块

**请求参数：** 无

**返回值：** 无

**配置参数：**
- CRC 校验：开启
- 重传：500us + 10次
- 动态载荷：使能
- ACK 载荷：使能
- 频道：40
- 速率：2Mbps
- 功率：0dBm

**示例：**
```c
SI24R1_Config();
```

---

#### 8.6 检测 Si24R1

**接口名称：** `SI24R1_Check(void)`

**功能描述：** 检测 Si24R1 是否存在

**请求参数：** 无

**返回值：**
- 类型：`uint8_t`
- `0`：检测成功
- `1`：检测失败

**示例：**
```c
if (SI24R1_Check() == 0) {
    safe_println("Si24R1 detected");
} else {
    safe_println("Si24R1 not detected");
}
```

---

#### 8.7 发送数据包

**接口名称：** `SI24R1_TxPacket(uint8_t* txbuf)`

**功能描述：** 发送数据包

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| txbuf | uint8_t* | 发送缓冲区（32字节） |

**返回值：** 无

**流程：**
1. 清空发送FIFO
2. 清除状态标志
3. 写入数据
4. 启动发送（CE高电平至少100us）

**示例：**
```c
uint8_t data[32] = { /* 数据 */ };
SI24R1_TxPacket(data);
```

---

#### 8.8 设置为接收模式

**接口名称：** `SI24R1_RX_Mode(void)`

**功能描述：** 设置 Si24R1 为接收模式

**请求参数：** 无

**返回值：** 无

**示例：**
```c
SI24R1_RX_Mode();
```

---

#### 8.9 设置为发送模式

**接口名称：** `SI24R1_TX_Mode(void)`

**功能描述：** 设置 Si24R1 为发送模式（广播）

**请求参数：** 无

**返回值：** 无

**示例：**
```c
SI24R1_TX_Mode();
```

---

#### 8.10 设置为单播发送模式

**接口名称：** `SI24R1_TX_Unicast_Mode(uint8_t* unicast_addr)`

**功能描述：** 设置 Si24R1 为单播发送模式

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| unicast_addr | uint8_t* | 单播地址（5字节） |

**返回值：** 无

**示例：**
```c
uint8_t addr[5] = {0x34, 0x43, 0x10, 0x10, 0x01};
SI24R1_TX_Unicast_Mode(addr);
```

---

### 9. 工具函数接口

#### 9.1 计算校验和

**接口名称：** `calc_checksum(const CtrlSignalTypedef* signal)`

**功能描述：** 计算控制信号的校验和

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| signal | const CtrlSignalTypedef* | 控制信号指针 |

**返回值：**
- 类型：`uint8_t`
- 校验和（所有字节和的低8位，跳过checksum字段）

**示例：**
```c
CtrlSignalTypedef signal;
// 填充signal...
uint8_t checksum = calc_checksum(&signal);
signal.checksum = checksum;
```

---

#### 9.2 线程安全打印

**接口名称：** `safe_print(const char* str)` / `safe_print(int n)`

**功能描述：** 线程安全的串口打印

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| str | const char* | 字符串 |
| n | int | 整数 |

**返回值：** 无

**特性：**
- 使用互斥锁保护
- 支持字符串和整数

**示例：**
```c
safe_print("Hello, ");
safe_print(123);
safe_println();
```

---

#### 9.3 线程安全打印（带换行）

**接口名称：** `safe_println(const char* format, ...)` / `safe_println(int n)`

**功能描述：** 线程安全的格式化打印（带换行）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| format | const char* | 格式化字符串 |
| ... | ... | 可变参数 |
| n | int | 整数 |

**返回值：** 无

**特性：**
- 使用互斥锁保护
- 支持格式化输出

**示例：**
```c
safe_println("Device ID: 0x%02X, Seq: %u", device_id, seq_num);
safe_println(123);
```

---

#### 9.4 线程安全格式化打印

**接口名称：** `safe_printf(const char* format, ...)`

**功能描述：** 线程安全的格式化打印（不带换行）

**请求参数：**
| 参数名 | 类型 | 描述 |
|--------|------|------|
| format | const char* | 格式化字符串 |
| ... | ... | 可变参数 |

**返回值：** 无

**示例：**
```c
safe_printf("Device ID: 0x%02X, Seq: %u", device_id, seq_num);
```

---

## 常量定义

### 控制信号类型

| 常量名 | 值 | 描述 |
|--------|-----|------|
| `CTRL_SIGNAL_EMERGENCY_STOP` | 0x80 | 紧急停止（最高优先级） |
| `CTRL_SIGNAL_RESET` | 0x40 | 复位 |
| `CTRL_SIGNAL_STOP` | 0x20 | 停止录制 |
| `CTRL_SIGNAL_PAUSE` | 0x10 | 暂停录制 |
| `CTRL_SIGNAL_RESUME` | 0x08 | 恢复录制 |
| `CTRL_SIGNAL_START` | 0x04 | 开始 |
| `CTRL_SIGNAL_CALIBRATE` | 0x02 | 校准ICM陀螺仪 |
| `CTRL_SIGNAL_SYNC` | 0x01 | 时间戳同步 |

### 通信标志

| 常量名 | 值 | 描述 |
|--------|-----|------|
| `COMM_FLAG_SYN` | 0x01 | 同步 |
| `COMM_FLAG_ACK` | 0x02 | 确认 |
| `COMM_FLAG_URG` | 0x04 | 紧急数据 |
| `COMM_FLAG_RST` | 0x08 | 重置连接 |
| `COMM_FLAG_FIN` | 0x10 | 结束连接 |
| `COMM_FLAG_PSH` | 0x20 | 推送 |
| `COMM_FLAG_TIMEOUT` | 0x40 | 超时 |
| `COMM_FLAG_ERROR` | 0x80 | 错误 |

### 包类型

| 常量名 | 值 | 描述 |
|--------|-----|------|
| `PACKET_TYPE_CONTROL` | 0x01 | 正常控制信号 |
| `PACKET_TYPE_HANDSHAKES` | 0x02 | 使用三次握手 |
| `PACKET_TYPE_NAK_RETRANSMIT_REQUEST` | 0x04 | NAK重传请求 |
| `PACKET_TYPE_NAK_RETRANSMIT_RESPONSE` | 0x08 | NAK重传响应 |
| `PACKET_TYPE_KEEP_ALIVE` | 0x10 | 定期保活包 |
| `PACKET_TYPE_INITIALIZE` | 0x20 | 初始化从机三次握手包 |

### 扩展标志

| 常量名 | 值 | 描述 |
|--------|-----|------|
| `FLAG_EXTENDED_EMPTY` | 0x00 | 非扩展包，无有效数据 |
| `FLAG_VALID_SIGNAL` | 0x01 | 包含有效信号数据 |
| `FLAG_IS_RETRANSMIT` | 0x02 | 重传包 |
| `FLAG_BURST_MODE` | 0x04 | 突发模式 |
| `FLAG_ENCRYPTED` | 0x08 | 加密数据 |

### 数据标志

| 常量名 | 值 | 描述 |
|--------|-----|------|
| `ICM_RAW_DATA_VALID` | 0xF1 | 原始数据有效 |
| `ICM_YAWPITCHROLL_VALID` | 0xF2 | 解算后角度数据有效 |
| `ICM_TIME_VALID` | 0xF4 | 时间戳有效 |
| `ICM_DATA_RESERVED` | 0xF8 | 保留标志 |

### 其他常量

| 常量名 | 值 | 描述 |
|--------|-----|------|
| `CONTROLLER_ID` | 0xFE | 控制器ID |
| `TARGET_BROADCAST` | 0xFF | 广播地址 |
| `VERSION_TYPE` | 0x0101 | 版本号 |
| `PAYLOAD_SIZE` | 32 | 最大数据包长度 |
| `CHANNEL` | 40 | 通信频道 |
| `MAX_DEVICES` | 10 | 最大设备数 |
| `CACHE_SIZE` | 24 | 每个设备缓存的数据包数量 |
| `SEQ_DIFF_THRESHOLD` | 2 | 序号差阈值 |
| `MAX_ACK_WAIT_MS` | 2000 | 最大ACK等待时间 |
| `TX_QUEUE_SIZE` | 32 | 发送缓冲区队列大小 |
| `CTRL_QUEUE_SIZE` | 16 | 控制信号队列大小 |

---

## 引脚配置

### Si24R1 引脚

| 引脚 | GPIO | 描述 |
|------|------|------|
| CE | 10 | 芯片使能 |
| CSN | 9 | SPI片选 |
| SCK | 14 | SPI时钟 |
| MISO | 12 | SPI主入从出 |
| MOSI | 13 | SPI主出从入 |

### BLE 配置

| 配置项 | 值 |
|--------|-----|
| 服务器名称 | "ESP32-S3-RF-BLE" |
| 服务UUID | 91bad492-b950-4226-aa2b-4ede9fa42f59 |
| 特征UUID | cba1d466-344c-4be3-ab3f-189f80dd7518 |

---

## 任务调度

### FreeRTOS 任务

| 任务名称 | 优先级 | 核心号 | 描述 |
|----------|--------|--------|------|
| `boot_sensor_task` | 5 | 0 | 传感器启动任务 |
| `ack_processor_task` | 6 | 1 | ACK处理任务 |
| `nak_handler_task` | 5 | 0 | NAK处理任务 |
| 主循环 | - | - | 数据接收和BLE转发 |

### 同步机制

- **互斥锁：** `g_print_mutex`（打印保护）、`g_ack_mutex`（ACK等待器保护）
- **事件组：** `boot_sensors_event_group`（传感器启动事件）
- **队列：** `g_nak_queue`（NAK请求队列）

---

## 错误处理

### 错误码

| 错误码 | 描述 |
|--------|------|
| 0 | 成功 |
| 1 | 失败/超时 |
| 0xFF | 无效指针（BLE控制信号解析） |

### 常见错误及处理

1. **Si24R1 检测失败**
   - 检查接线
   - 检查电源供应
   - 检查SPI配置

2. **校验和错误**
   - 自动触发NAK重传
   - 检查数据完整性

3. **ACK 超时**
   - 检查设备连接状态
   - 检查无线信号强度
   - 增加超时时间

4. **队列满**
   - 控制队列满：丢弃新包
   - 发送队列满：移除最旧数据

---

## 注意事项

1. **线程安全**
   - 所有打印操作使用 `safe_print` 系列函数
   - 共享资源访问使用互斥锁保护

2. **内存管理**
   - 控制信号结构体使用 `packed` 属性确保32字节对齐
   - BLE数据传输使用固定32字节缓冲区

3. **时序要求**
   - CE高电平至少100us确保发送启动
   - 接收模式稳定需要至少30us
   - 三次握手超时时间根据实际情况调整

4. **序列号管理**
   - 主机序列号递增
   - 从机序列号同步机制
   - 缓存机制处理序列号差异

5. **重传机制**
   - TTL控制最大重传次数（默认5次）
   - NAK机制处理发送和接收超时
   - 发送队列缓存用于重传

---

## 版本历史

| 版本 | 日期 | 变更说明 |
|------|------|----------|
| 1.2.2 | 2025-02-27 | 更新控制信号处理逻辑 |
| 1.1.1 | 2025-01-28 | 初始版本 |

---

## 许可证

Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.