# STM32 `raw_acc_out` / `raw_gyro_out` ↔ Flutter 图表渲染兼容性审查

---

## 一、数据链路完整还原

首先梳理 `accel[]`/`gyro[]` 的单位流向：

```
ICM45686_GetRawData()
    └─ accel[] : float, 单位 g
    └─ gyro[]  : float, 单位 dps（经校准）
          │
          ▼
raw_acc_out[i]  = (int16_t)(accel[i] / ACCEL_SCALE)
                           ──────────────────────────
                           g ÷ (g/LSB) = ADC原始计数(LSB)

raw_gyro_out[i] = (int16_t)(gyro[i] / GYRO_SCALE)
                           ───────────────────────
                           dps ÷ (dps/LSB) = ADC原始计数(LSB)
          │
          ▼ (无线传输)
          │
Flutter 解析层（未展示，但必须存在）
    accelMg[i] = raw_acc_out[i] * ACCEL_SCALE * 1000.0   → mg
    gyroDps[i] = raw_gyro_out[i] * GYRO_SCALE             → dps
          │
          ▼
图表渲染
    accel图表 : accelMg[i] / 1000.0  → 以 g 显示
    gyro图表  : gyroDps[i]           → 以 °/s 显示
```

---

## 二、严重问题（Critical）

~~### 🔴 问题1：`raw_gyro_out` 在满量程时整数溢出(已解决，使用方案B)~~

这是最高优先级 Bug，会静默产生错误数据。

```c
// 满量程 ±2000 dps 时：
// GYRO_SCALE = 2000*2/65536 = 0.061035... dps/LSB
// 2000.0f / 0.0610f = 32786.9 → 超出 int16_t 上限 32767！

raw_gyro_out[i] = (int16_t)(gyro[i] / GYRO_SCALE);
// gyro=+2000dps → 32787 → 截断为 int16 → -32749 ← 符号翻转！
```

**量化分析：**

| gyro 真值 | 除以 GYRO_SCALE | int16_t 截断结果 | Flutter还原值 |
|---|---|---|---|
| 1500 dps | 24590.2 | 24590 | 1499.99 dps ✅ |
| 1999 dps | 32770.5 | 32767 (clamp) | 1999.98 dps ≈✅ |
| **2000 dps** | **32786.9** | **-32749 ← 溢出！** | **-1997.0 dps ❌** |

**修复方案（两选一）：**

```c
// 方案A（推荐）：直接发送物理量，整数化
// gyro单位dps，±2000 dps完全在int16范围内，分辨率1dps
raw_gyro_out[i] = (int16_t)fmaxf(-32000.0f, fminf(32000.0f, gyro[i]));
// Flutter端：gyroDps[i] = raw_gyro_out[i].toDouble()  (1 dps/LSB)

// 方案B：保留LSB方案但加饱和保护
raw_gyro_out[i] = (int16_t)fmaxf(-32767.0f, 
                    fminf(32767.0f, gyro[i] / GYRO_SCALE));
```

---

### 🔴 问题2：`raw_acc_out` 单位是 LSB，但 Flutter 图表注释混淆了单位

```c
// STM32：accel单位g，除以SCALE得到LSB
raw_acc_out[i] = (int16_t)(accel[i] / ACCEL_SCALE);
// 静止时 accel[Z]=1g → 1.0/0.000488 = 2049 LSB  ← 发送的是2049
```

```dart
// Flutter图表：
xSpots.add(FlSpot(x, recentData[i].accelMg[0] / 1000.0));
// 若 accelMg 直接存的是 LSB=2049：
// 2049 / 1000 = 2.049 "g" → 显示2g，而真实值应为1g！（2倍误差）
```

**Flutter 解析层必须执行正确的还原：**

```dart
// ✅ 正确还原（假设Flutter收到的是LSB）
const double ACCEL_SCALE = 0.000488; // g/LSB
const double GYRO_SCALE  = 0.0610;  // dps/LSB

// mg字段
packet.accelMg[i] = rawAccLsb[i] * ACCEL_SCALE * 1000.0;
// 1g → 2049 LSB × 0.000488 × 1000 = 1000.0 mg ✅

// dps字段
packet.gyroDps[i] = rawGyroLsb[i] * GYRO_SCALE;
// 100dps → 1639 LSB × 0.0610 = 99.98 dps ✅
```

---

## 三、中等问题（Warning）

### 🟡 问题3：陀螺仪图表量程与硬件量程严重不匹配

```dart
minY: -200, maxY: 200,  // 图表仅显示 ±200 dps
// 硬件满量程: ±2000 dps
// 可见范围只有满量程的 10%！
```

动捕场景中手腕/手指的快速运动角速度评估：

| 动作 | 典型角速度 | 当前图表能否显示 |
|---|---|---|
| 慢速抬手 | ±50 dps | ✅ |
| 正常手势 | ±200~500 dps | ⚠️ 部分裁切 |
| 快速挥手 | ±800~1200 dps | ❌ 完全不可见 |
| 甩手/击打 | ±1500~2000 dps | ❌ 完全不可见 |

**建议修改：**
```dart
// 选项A：固定扩大量程
minY: -2000, maxY: 2000,
horizontalInterval: 400,  // 对应网格线

// 选项B（更优）：动态自适应量程
double maxGyro = recentData
    .expand((d) => d.gyroDps)
    .map((v) => v.abs())
    .fold(200.0, math.max);
double dynamicMax = (maxGyro * 1.2).ceilToDouble();
// minY: -dynamicMax, maxY: dynamicMax
```

---

### 🟡 问题4：`accelMg` 的语义歧义——线性加速度 vs 总加速度

STM32 同时产生两路加速度数据，语义完全不同：

```c
// 路径A：raw_acc_out → 包含重力的总加速度（g为单位）
raw_acc_out[i] = (int16_t)(accel[i] / ACCEL_SCALE);
// 静止时 Z轴 ≈ ±1g（取决于朝向）

// 路径B：lin_acc_out → 剔除重力的纯线性加速度（mg为单位）
lin_acc_out[0] = (int16_t)((accel[0] - vx) * 1000.0f);
// 静止时所有轴 ≈ 0 mg
```

Flutter 图表的 `accelMg` 对应哪路数据，图表意义截然不同：

| 数据源 | 静止时Z轴显示值 | 运动时意义 | 适合动捕用途 |
|---|---|---|---|
| `raw_acc_out`（总加速度） | 约 ±1g | 含重力偏置，难以判断运动幅度 | 一般 |
| `lin_acc_out`（线性加速度）| 约 0g | 纯运动信息，无重力干扰 | **更优** |

建议明确区分并同时提供两路，或以 `lin_acc_out` 作为 `accelMg` 的数据源。

---

### 🟡 问题5：加速度图表量程 ±10g，但硬件满量程 ±16g

```dart
minY: -10, maxY: 10,   // 丢失 6g 的显示范围
// 硬件: ±16g
```

动捕中手臂快速挥舞的峰值加速度可达 ±8~12g，±10g 裁切会导致图表波形平顶，误导调试判断。建议至少设为 ±16g，或同样使用动态量程。

---

## 四、兼容性总结

| # | 问题 | 严重度 | 影响 |
|---|---|---|---|
| 1 | ~~gyro满量程时int16溢出，符号翻转~~ | 🔴 Critical | 2000 dps附近数据完全错误 |
| 2 | raw_acc_out是LSB，Flutter需正确乘以SCALE | 🔴 Critical | 不乘SCALE则accel数值有2倍系统误差 |
| 3 | 陀螺仪图表量程±200 vs 硬件±2000 | 🟡 Warning | 快速运动数据不可见 |
| 4 | accelMg总加速度/线性加速度语义不明 | 🟡 Warning | 动捕分析数据含义错误 |
| 5 | 加速度图表量程±10g vs 硬件±16g | 🟢 Minor | 极端运动时波形裁切 |

**立即需要确认的两件事：**
1. Flutter 的 `IMUDataPacket` 解析层是否正确乘以 `ACCEL_SCALE×1000` 和 `GYRO_SCALE`；
2. 在 STM32 端对 `gyro[i] / GYRO_SCALE` 加饱和保护，防止满量程溢出。