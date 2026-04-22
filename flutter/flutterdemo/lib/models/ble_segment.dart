// ignore_for_file: constant_identifier_names
import 'dart:math' as math;
import 'dart:typed_data';



// ==================== 协议常量定义 ====================

// UUID（必须与ESP32完全一致）
const String CONTROL_CHAR_UUID = "11111111-344c-4be3-ab3f-189f80dd7518";    // Write
const String STATUS_CHAR_UUID = "22222222-344c-4be3-ab3f-189f80dd7518";      // Notify
const String DATA_STREAM_CHAR_UUID = "cba1d466-344c-4be3-ab3f-189f80dd7518";   // Notify

// 控制命令类型（与ESP32端枚举对应，按小端序优先级从高到低）
class CmdType {
  static const int CTRL_SIGNAL_EMERGENCY_STOP = 0x80;   // 紧急停止
  static const int CTRL_SIGNAL_RESET = 0x40;             // 复位
  static const int CTRL_SIGNAL_STOP = 0x20;              // 停止录制
  static const int CTRL_SIGNAL_PAUSE = 0x10;             // 暂停录制
  static const int CTRL_SIGNAL_RESUME = 0x08;            // 恢复录制
  static const int CTRL_SIGNAL_START = 0x04;             // 开始
  static const int CTRL_SIGNAL_CALIBRATE = 0x02;         // 标正以去除安装方向和零偏的影响
  static const int CTRL_SIGNAL_SYNC = 0x01;              // 同步包
}

// 状态包类型
class StatusType {
  static const int BLE_NOTIFY_ACK = 0x01;    // 指令确认
  static const int BLE_NOTIFY_STATUS = 0x02; // 周期健康状态
}

// 系统状态
class SysState {
  static const int ESP32_STATE_NOT_INITIALIZED  = 0;
  static const int ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED = 1;
  static const int ESP32_STATE_BEACONING = 2;
  static const int ESP32_STATE_RECORDING= 3;
  static const int ESP32_STATE_PAUSED= 4;
  static const int ESP32_STATE_DISCONNECTED= 5;
  static const int ESP32_STATE_CALIBRATING = 6;
  static const int ESP32_STATE_ERROR= 255;
}

// ACK结果码
class AckResult {
  static const int SUCCESS = 0x00;
  static const int FAILED = 0x01;
  static const int STATE_CONFLICT = 0x02;
}

// ==================== 数据模型 ====================

/// 控制指令包（Flutter -> ESP32），10字节固定长度
class BleControlPacket {
  final int cmdType;
  final int cmdSeq;
  final int flutterTime; // 毫秒时间戳
  final List<int> params; // 4字节参数

  BleControlPacket({
    required this.cmdType,
    required this.cmdSeq,
    this.flutterTime = 0,
    this.params = const [0, 0, 0, 0],
  });

  Uint8List toBytes() {
    final buffer = ByteData(10);
    buffer.setUint8(0, cmdType);
    buffer.setUint8(1, cmdSeq);
    buffer.setUint32(2, flutterTime & 0xFFFFFFFF, Endian.little);
    for (int i = 0; i < 4; i++) {
      buffer.setUint8(6 + i, params[i] & 0xFF);
    }
    return buffer.buffer.asUint8List();
  }
}

/// ACK确认包（ESP32 -> Flutter）
/// 固件Bug兼容：
///   - ESP32发送sizeof(BleAckData_t)=3字节（从BleStatusPkt_t起始拷贝），
///     实际只包含 [type, ack_cmd_type, ack_cmd_seq]，缺少result_code
///   - ESP32返回 ack_cmd_seq = cmd_seq + 1（偏移+1）
class BleAckData {
  final int ackCmdType;
  final int ackCmdSeq;
  final int resultCode;

  BleAckData({
    required this.ackCmdType,
    required this.ackCmdSeq,
    required this.resultCode,
  });

  factory BleAckData.fromBytes(List<int> bytes) {
    if (bytes.length < 2) throw FormatException('ACK包长度不足');
    return BleAckData(
      ackCmdType: bytes[0],
      ackCmdSeq: bytes[1],
      resultCode: bytes.length >= 3 ? bytes[2] : AckResult.SUCCESS,
    );
  }

  int get originalCmdSeq => (ackCmdSeq - 1) & 0xFF;

  bool get isSuccess => resultCode == AckResult.SUCCESS;
  bool get isFailed => resultCode == AckResult.FAILED;
  bool get isConflict => resultCode == AckResult.STATE_CONFLICT;

  String get resultText {
    switch (resultCode) {
      case AckResult.SUCCESS: return '成功';
      case AckResult.FAILED: return '失败';
      case AckResult.STATE_CONFLICT: return '状态冲突';
      default: return '未知($resultCode)';
    }
  }

  String get cmdTypeName {
    switch (ackCmdType) {
      case CmdType.CTRL_SIGNAL_EMERGENCY_STOP: return '紧急停止';
      case CmdType.CTRL_SIGNAL_RESET: return '复位';
      case CmdType.CTRL_SIGNAL_STOP: return '停止录制';
      case CmdType.CTRL_SIGNAL_PAUSE: return '暂停录制';
      case CmdType.CTRL_SIGNAL_RESUME: return '恢复录制';
      case CmdType.CTRL_SIGNAL_START: return '开始';
      case CmdType.CTRL_SIGNAL_CALIBRATE: return '校准';
      case CmdType.CTRL_SIGNAL_SYNC: return '同步';
      default: return '0x${ackCmdType.toRadixString(16)}';
    }
  }
}

/// 节点健康状态
class NodeHealth {
  final int nodeId;
  final int battery;     // 0-100
  final int packetLoss;  // 0-100%

  NodeHealth({
    required this.nodeId,
    required this.battery,
    required this.packetLoss,
  });

  factory NodeHealth.fromBytes(List<int> bytes, int offset) {
    if (bytes.length < offset + 3) throw FormatException('节点健康数据长度不足');
    return NodeHealth(
      nodeId: bytes[offset],
      battery: bytes[offset + 1],
      packetLoss: bytes[offset + 2],
    );
  }
}

/// 周期健康状态包
class BleHealthData {
  final int sysState;
  final int activeNodes;
  final List<NodeHealth> nodes;

  BleHealthData({
    required this.sysState,
    required this.activeNodes,
    required this.nodes,
  });

  factory BleHealthData.fromBytes(List<int> bytes) {
    if (bytes.length < 2) throw FormatException('健康包长度不足');
    final sysState = bytes[0];
    final activeNodes = bytes[1];
    final nodes = <NodeHealth>[];

    for (int i = 0; i < activeNodes && i < 15; i++) {
      final offset = 2 + i * 3;
      if (bytes.length >= offset + 3) {
        nodes.add(NodeHealth.fromBytes(bytes, offset));
      }
    }

    return BleHealthData(
      sysState: sysState,
      activeNodes: activeNodes,
      nodes: nodes,
    );
  }

  String get sysStateText {
    switch (sysState) {
      case SysState.ESP32_STATE_NOT_INITIALIZED: return '未初始化';
      case SysState.ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED: return '已连接未启动';
      case SysState.ESP32_STATE_BEACONING: return '设备就绪';
      case SysState.ESP32_STATE_RECORDING: return '录制中';
      case SysState.ESP32_STATE_PAUSED: return '已暂停';
      case SysState.ESP32_STATE_DISCONNECTED: return '已断连';
      case SysState.ESP32_STATE_CALIBRATING: return '校准中';
      case SysState.ESP32_STATE_ERROR: return '错误';
      default: return '未知($sysState)';
    }
  }
}

/// IMU四元数（Q15定点 -> double）
class ImuQuaternion {
  final double w, x, y, z;
  const ImuQuaternion(this.w, this.x, this.y, this.z);

  static ImuQuaternion identity() => const ImuQuaternion(1, 0, 0, 0);

  ImuQuaternion conjugate() => ImuQuaternion(w, -x, -y, -z);

  ImuQuaternion inverse() {
    final norm2 = w*w + x*x + y*y + z*z;
    if (norm2 < 1e-10) return ImuQuaternion.identity();
    return ImuQuaternion(w/norm2, -x/norm2, -y/norm2, -z/norm2);
  }

  ImuQuaternion normalize() {
    final len = math.sqrt(w * w + x * x + y * y + z * z);
    if (len < 1e-10) return const ImuQuaternion(1, 0, 0, 0);
    return ImuQuaternion(w / len, x / len, y / len, z / len);
  }

  ImuQuaternion multiply(ImuQuaternion other) {
    return ImuQuaternion(
      w * other.w - x * other.x - y * other.y - z * other.z,
      w * other.x + x * other.w + y * other.z - z * other.y,
      w * other.y - x * other.z + y * other.w + z * other.x,
      w * other.z + x * other.y - y * other.x + z * other.w,
    );
  }

  @override
  String toString() => 'Quat(w:${w.toStringAsFixed(4)}, x:${x.toStringAsFixed(4)}, '
      'y:${y.toStringAsFixed(4)}, z:${z.toStringAsFixed(4)})';
}

/// IMU数据帧（对应协议IMUDataFrame_t，31字节）
/// 字段布局:
///   node_id          : uint8_t    (1B, 偏移0)
///   seq_num          : uint16_t LE (2B, 偏移1-2)
///   accel[3]         : int16_t×3 LE (6B, 偏移3-8)
///   gyro[3]          : int16_t×3 LE (6B, 偏移9-14)
///   linear_acc[3]    : int16_t×3 LE (6B, 偏移15-20)
///   quat[4]          : int16_t×4 LE (8B, 偏移21-28, Q15定点格式, 缩放系数32768)
///   local_time_delta : uint16_t LE (2B, 偏移29-30)
class IMUDataFrame {
  final int nodeId;
  final int seqNum;
  final List<double> accel;       // 原始加速度XYZ
  final List<double> gyro;        // 原始角速度XYZ
  final List<double> linearAcc;   // 线性加速度XYZ
  final ImuQuaternion quat;       // 四元数 [W,X,Y,Z]
  final int localTimeDelta;       // ms

  IMUDataFrame({
    required this.nodeId,
    required this.seqNum,
    required this.accel,
    required this.gyro,
    required this.linearAcc,
    required this.quat,
    required this.localTimeDelta,
  });

  // 与STM32修复后的 ACCEL_SCALE / GYRO_SCALE 一致
  static const double kAccelScale = 4000.0 / 32767.0;  // mg/LSB → 还原为 mg
  static const double kGyroScale  = 1000.0 / 32767.0;  // dps/LSB → 还原为 dps

  factory IMUDataFrame.fromBytes(List<int> bytes, int offset) {
    if (bytes.length < offset + 31) throw FormatException('IMU帧长度不足');
    final buf = ByteData.sublistView(Uint8List.fromList(bytes), offset);

    final nodeId = buf.getUint8(0);
    final seqNum = buf.getUint16(1, Endian.little);

    // accel：还原为 mg
    final accel = List.generate(
      3, (j) => buf.getInt16(3 + j * 2, Endian.little) * kAccelScale,
    );

    // gyro：还原为 dps
    final gyro = List.generate(
      3, (j) => buf.getInt16(9 + j * 2, Endian.little) * kGyroScale,
    );

    // linear_acc：STM32存入单位已是mg，直接.toDouble()即可
    // (accel_g - gravity_g) * 1000 → mg，不需要额外系数
    final linearAcc = List.generate(
      3, (j) => buf.getInt16(15 + j * 2, Endian.little).toDouble(),
    );

    // quat：Q15，与现有解码一致，无需改动
    final qw = buf.getInt16(21, Endian.little) / 32768.0;
    final qx = buf.getInt16(23, Endian.little) / 32768.0;
    final qy = buf.getInt16(25, Endian.little) / 32768.0;
    final qz = buf.getInt16(27, Endian.little) / 32768.0;

    final timeDelta = buf.getUint16(29, Endian.little);

    return IMUDataFrame(
      nodeId: nodeId,
      seqNum: seqNum,
      accel: accel,           // 单位：mg
      gyro: gyro,             // 单位：dps
      linearAcc: linearAcc,   // 单位：mg（线性加速度）
      quat: ImuQuaternion(qw, qx, qy, qz),
      localTimeDelta: timeDelta,
    );
  }

  static String csvHeader() {
    return 'nodeId,seqNum,'
        'accelX,accelY,accelZ,'
        'gyroX,gyroY,gyroZ,'
        'linearAccX,linearAccY,linearAccZ,'
        'quatW,quatX,quatY,quatZ,'
        'localTimeDelta,receivedTimeMs';
  }

  String toCsvString() {
    return '$nodeId,$seqNum,'
        '${accel[0]},${accel[1]},${accel[2]},'
        '${gyro[0]},${gyro[1]},${gyro[2]},'
        '${linearAcc[0]},${linearAcc[1]},${linearAcc[2]},'
        '${quat.w},${quat.x},${quat.y},${quat.z},'
        '$localTimeDelta,${DateTime.now().millisecondsSinceEpoch}';
  }

  static IMUDataFrame? fromCsvLine(String line) {
    try {
      final parts = line.split(',');
      if (parts.length < 16) return null;
      return IMUDataFrame(
        nodeId: int.parse(parts[0]),
        seqNum: int.parse(parts[1]),
        accel: [double.parse(parts[2]), double.parse(parts[3]), double.parse(parts[4])],
        gyro: [double.parse(parts[5]), double.parse(parts[6]), double.parse(parts[7])],
        linearAcc: [double.parse(parts[8]), double.parse(parts[9]), double.parse(parts[10])],
        quat: ImuQuaternion(
          double.parse(parts[11]),
          double.parse(parts[12]),
          double.parse(parts[13]),
          double.parse(parts[14]),
        ),
        localTimeDelta: int.parse(parts[15]),
      );
    } catch (e) {
      return null;
    }
  }

  static const int calibSeqSuccess = 0x4000;
  static const int calibSeqFailed = 0x0000;

  bool get isCalibrationFrame {
    final seqOk = seqNum == calibSeqSuccess || seqNum == calibSeqFailed;
    if (!seqOk) return false;
    return accel[0] == 0 && accel[1] == 0 && accel[2] == 0 &&
        gyro[0] == 0 && gyro[1] == 0 && gyro[2] == 0 &&
        linearAcc[0] == 0 && linearAcc[1] == 0 && linearAcc[2] == 0;
  }

  bool get isCalibrationSuccess => seqNum == calibSeqSuccess;

  bool get isCalibrationFailed => seqNum == calibSeqFailed && isCalibrationFrame;

  IMUDataFrame copyWithQuat(ImuQuaternion newQuat) {
    return IMUDataFrame(
      nodeId: nodeId,
      seqNum: seqNum,
      accel: List.from(accel),
      gyro: List.from(gyro),
      linearAcc: List.from(linearAcc),
      quat: newQuat,
      localTimeDelta: localTimeDelta,
    );
  }
}

/// 数据流包（批量IMU数据）
class BleDataStreamPacket {
  final int frameCount;
  final List<IMUDataFrame> frames;

  BleDataStreamPacket({
    required this.frameCount,
    required this.frames,
  });

  factory BleDataStreamPacket.fromBytes(List<int> bytes) {
    if (bytes.isEmpty) throw FormatException('数据流包为空');
    final frameCount = bytes[0];
    if (frameCount < 1 || frameCount > 7) {
      throw FormatException('非法帧数量: $frameCount');
    }

    final frames = <IMUDataFrame>[];
    for (int i = 0; i < frameCount; i++) {
      final offset = 1 + i * 31;
      if (bytes.length >= offset + 31) {
        frames.add(IMUDataFrame.fromBytes(bytes, offset));
      }
    }

    return BleDataStreamPacket(frameCount: frameCount, frames: frames);
  }

  static bool looksLikeImuData(List<int> bytes) {
    if (bytes.isEmpty) return false;
    final firstByte = bytes[0];
    if (firstByte < 1 || firstByte > 7) return false;
    final expectedLen = 1 + firstByte * 31;
    return bytes.length >= expectedLen;
  }
}

/// 指令执行状态（用于UI显示）
enum CommandStatus {
  idle,
  pending,
  success,
  failed,
  conflict,
  timeout,
}

/// 指令执行结果记录
class CommandResult {
  final int cmdType;
  final int cmdSeq;
  final CommandStatus status;
  final DateTime timestamp;

  CommandResult({
    required this.cmdType,
    required this.cmdSeq,
    required this.status,
    required this.timestamp,
  });

  String get cmdTypeName {
    switch (cmdType) {
      case CmdType.CTRL_SIGNAL_EMERGENCY_STOP: return '紧急停止';
      case CmdType.CTRL_SIGNAL_RESET: return '复位';
      case CmdType.CTRL_SIGNAL_STOP: return '停止录制';
      case CmdType.CTRL_SIGNAL_PAUSE: return '暂停录制';
      case CmdType.CTRL_SIGNAL_RESUME: return '恢复录制';
      case CmdType.CTRL_SIGNAL_START: return '开始';
      case CmdType.CTRL_SIGNAL_CALIBRATE: return '校准';
      case CmdType.CTRL_SIGNAL_SYNC: return '同步';
      default: return '0x${cmdType.toRadixString(16)}';
    }
  }

  String get statusText {
    switch (status) {
      case CommandStatus.idle: return '空闲';
      case CommandStatus.pending: return '等待确认...';
      case CommandStatus.success: return '成功';
      case CommandStatus.failed: return '失败';
      case CommandStatus.conflict: return '状态冲突';
      case CommandStatus.timeout: return '超时';
    }
  }
}
