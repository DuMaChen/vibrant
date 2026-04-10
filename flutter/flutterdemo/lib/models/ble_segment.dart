import 'dart:typed_data';



// ==================== 协议常量定义 ====================

// UUID（必须与ESP32完全一致）
const String CONTROL_CHAR_UUID = "11111111-344c-4be3-ab3f-189f80dd7518";    // Write
const String STATUS_CHAR_UUID = "22222222-344c-4be3-ab3f-189f80dd7518";      // Notify
const String DATA_STREAM_CHAR_UUID = "cba1d466-344c-4be3-ab3f-189f80dd7518";   // Notify

// 控制命令类型（与ESP32端枚举对应）
class CmdType {
  static const int CTRL_SIGNAL_EMERGENCY_STOP = 0x80;   // 紧急停止
  static const int CTRL_SIGNAL_RESET = 0x40; // 复位
  static const int CTRL_SIGNAL_STOP = 0x20;     // 停止
  static const int CTRL_SIGNAL_PAUSE = 0x10;     // 暂停
  static const int CTRL_SIGNAL_RESUME = 0x08; // 继续
  static const int CTRL_SIGNAL_START = 0x04;     // 开始
  static const int CTRL_SIGNAL_CALIBRATE = 0x02;     // 校准
  static const int CTRL_SIGNAL_SYNC = 0x01;     // 同步
}

// 状态包类型
class StatusType {
  static const int BLE_NOTIFY_ACK = 0x01;    // 指令确认
  static const int BLE_NOTIFY_STATUS = 0x02; // 周期健康状态
}

// 系统状态
class SysState {
  static const int ESP32_STATE_NOT_INITIALIZED  = 0; // ESP32尚未初始化，也未与设备建立连接
  static const int ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED = 1; // ESP32连接到设备，但尚未启动
  static const int ESP32_STATE_BEACONING = 2; // ESP32完成启动后的节点发现，正常工作并等待指令
  static const int ESP32_STATE_RECORDING= 3; // ESP32正在录制，转发节点群发来的数据包
  static const int ESP32_STATE_PAUSED= 4; // ESP32暂停录制，可恢复或停止
  static const int ESP32_STATE_DISCONNECTED= 5; // ESP32与设备暂时断连，超时后自动重置
  static const int ESP32_STATE_ERROR= 255; // ESP32设备发生错误

}

// ACK结果码
class AckResult {
  static const int SUCCESS = 0x00;
  static const int FAILED = 0x01;
  static const int STATE_CONFLICT = 0x02;
}

// ==================== 数据模型 ====================

/// 控制指令包（Flutter -> ESP32）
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
    buffer.setUint32(2, flutterTime, Endian.little);
    for (int i = 0; i < 4; i++) {
      buffer.setUint8(6 + i, params[i]);
    }
    return buffer.buffer.asUint8List();
  }
}

/// ACK确认包（ESP32 -> Flutter）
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
    if (bytes.length < 3) throw FormatException('ACK包长度不足');
    return BleAckData(
      ackCmdType: bytes[0],
      ackCmdSeq: bytes[1],
      resultCode: bytes[2],
    );
  }

  bool get isSuccess => resultCode == AckResult.SUCCESS;
  String get resultText {
    switch (resultCode) {
      case AckResult.SUCCESS: return '成功';
      case AckResult.FAILED: return '失败';
      case AckResult.STATE_CONFLICT: return '状态冲突';
      default: return '未知($resultCode)';
    }
  }
}

/// 节点健康状态
class NodeHealth {
  final int nodeId;
  final int battery;     // 0-100
  final int packetLoss;  // 0-100 或 RSSI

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

    // 解析节点状态（每个节点3字节）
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
      case SysState.ESP32_STATE_NOT_INITIALIZED: return '未连接到设备';
      case SysState.ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED: return '蓝牙已连接 请按启动设备键';
      case SysState.ESP32_STATE_BEACONING: return '设备已就绪';
      case SysState.ESP32_STATE_RECORDING: return '录制中';
      case SysState.ESP32_STATE_PAUSED: return '暂停录制';
      default: return '未知($sysState)';
    }
  }
}

/// IMU数据帧
class ImuDataFrame {
  final int nodeId;
  final int timestampUs;  // 微秒时间戳
  final List<double> accel;    // g
  final List<double> gyro;     // dps
  final List<double> linearAcc; // g
  final List<double> quat;     // x,y,z,w

  ImuDataFrame({
    required this.nodeId,
    required this.timestampUs,
    required this.accel,
    required this.gyro,
    required this.linearAcc,
    required this.quat,
  });

  factory ImuDataFrame.fromBytes(List<int> bytes, int offset) {
    if (bytes.length < offset + 31) throw FormatException('IMU帧长度不足');

    final buffer = ByteData.sublistView(Uint8List.fromList(bytes), offset);

    return ImuDataFrame(
      nodeId: buffer.getUint8(0),
      timestampUs: buffer.getUint32(1, Endian.little),
      accel: [
        buffer.getInt16(5, Endian.little) / 1.0,
        buffer.getInt16(7, Endian.little) / 1.0,
        buffer.getInt16(9, Endian.little) / 1.0,
      ],
      gyro: [
        buffer.getInt16(11, Endian.little) / 1.0,  // 假设单位为0.1dps
        buffer.getInt16(13, Endian.little) / 1.0,
        buffer.getInt16(15, Endian.little) / 1.0,
      ],
      linearAcc: [
        buffer.getInt16(17, Endian.little) / 1000.0,
        buffer.getInt16(19, Endian.little) / 1000.0,
        buffer.getInt16(21, Endian.little) / 1000.0,
      ],
      quat: [
        buffer.getInt16(23, Endian.little) / 10000.0,
        buffer.getInt16(25, Endian.little) / 10000.0,
        buffer.getInt16(27, Endian.little) / 10000.0,
        buffer.getInt16(29, Endian.little) / 10000.0,
      ],
    );
  }
}

/// 数据流包（批量IMU数据）
class BleDataStreamPacket {
  final int frameCount;
  final List<ImuDataFrame> frames;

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

    final frames = <ImuDataFrame>[];
    for (int i = 0; i < frameCount; i++) {
      final offset = 1 + i * 31;
      if (bytes.length >= offset + 31) {
        frames.add(ImuDataFrame.fromBytes(bytes, offset));
      }
    }

    return BleDataStreamPacket(frameCount: frameCount, frames: frames);
  }
}

// ==================== BLE管理器 ====================



// ==================== 使用示例 ====================

/*
void main() async {
  final ble = BleManager();

  // 设置回调
  ble.onAckReceived = (ack) {
    print('ACK: 命令${ack.ackCmdType} -> ${ack.resultText}');
  };

  ble.onHealthStatus = (health) {
    print('系统状态: ${health.sysStateText}');
    for (final node in health.nodes) {
      print('  节点${node.nodeId}: 电量${node.battery}%');
    }
  };

  ble.onImuData = (packet) {
    for (final frame in packet.frames) {
      print('IMU[${frame.nodeId}]: accel=${frame.accel}');
    }
  };

  ble.onError = (err) => print('错误: $err');
  ble.onDisconnected = () => print('已断开');

  // 扫描并连接...
  final device = await scanAndSelectDevice();
  await ble.connect(device);

  // 发送命令
  final success = await ble.startRecording();
  print('开始录制: $success');

  // 接收数据...
}
*/