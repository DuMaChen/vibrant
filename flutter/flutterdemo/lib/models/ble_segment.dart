import 'dart:typed_data';
import 'ctrl_signal.dart';
import 'imu_data_packet.dart';

/// BLE分段数据结构（ESP32上位机通信专用）
/// 对应C结构体 BLE_SegmentTypedef
class BLESegment {
  // 版本号(高8位)+信号类型(低8位)
  final int versionType;
  // 整个结构体的总长度（包含data_packets）
  final int length;
  // ESP32主控MAC地址 (6字节)
  final List<int> controllerMacAddr;
  // 时间戳（毫秒级）
  final int timestamp;
  // 序列号
  final int sequenceNum;
  // 控制信号（同原CtrlSignal定义）
  final int controlSignal;
  // 通信标志（同原CtrlSignal定义）
  final int commFlag;
  // 响应的从机数量
  final int respondedSubsensorNum;
  // 校验和（前N字节累加和低8位）
  final int checksum;
  // IMU数据包包列表
  final List<IMUDataPacket> dataPackets;
  // 本地接收时间
  final DateTime receivedTime;

  BLESegment({
    required this.versionType,
    required this.length,
    required this.controllerMacAddr,
    required this.timestamp,
    required this.sequenceNum,
    required this.controlSignal,
    required this.commFlag,
    required this.respondedSubsensorNum,
    required this.checksum,
    required this.dataPackets,
  }) : receivedTime = DateTime.now();

  /// 计算校验和（匹配C端逻辑）
  int calculateChecksum() {
    int sum = 0;
    // 累加固定字段
    sum += (versionType >> 8) & 0xFF; // version_type高字节
    sum += versionType & 0xFF;        // version_type低字节
    sum += (length >> 8) & 0xFF;      // length高字节
    sum += length & 0xFF;             // length低字节

    // MAC地址6字节
    for (int i = 0; i < 6; i++) {
      sum += controllerMacAddr[i];
    }

    // timestamp 4字节
    sum += (timestamp >> 24) & 0xFF;
    sum += (timestamp >> 16) & 0xFF;
    sum += (timestamp >> 8) & 0xFF;
    sum += timestamp & 0xFF;

    // sequence_num 4字节
    sum += (sequenceNum >> 24) & 0xFF;
    sum += (sequenceNum >> 16) & 0xFF;
    sum += (sequenceNum >> 8) & 0xFF;
    sum += sequenceNum & 0xFF;

    sum += controlSignal;
    sum += commFlag;
    sum += respondedSubsensorNum;

    // 累加IMU数据包（每个32字节）
    for (var packet in dataPackets) {
      final packetBytes = _imuPacketToBytes(packet);
      for (var b in packetBytes) {
        sum += b;
      }
    }

    return sum & 0xFF; // 取低8位
  }

  /// 将IMU数据包转为字节数组（供校验和计算）
  Uint8List _imuPacketToBytes(IMUDataPacket packet) {
    final byteData = ByteData(32);
    int offset = 0;

    byteData.setUint16(offset, packet.pktSeq, Endian.little);
    offset += 2;
    byteData.setUint8(offset++, packet.dataFlag);
    byteData.setUint8(offset++, packet.sensorId);

    // 陀螺仪原始值
    byteData.setInt16(offset, packet.gyroRaw[0], Endian.little);
    offset += 2;
    byteData.setInt16(offset, packet.gyroRaw[1], Endian.little);
    offset += 2;
    byteData.setInt16(offset, packet.gyroRaw[2], Endian.little);
    offset += 2;

    // 加速度原始值
    byteData.setInt16(offset, packet.accelRaw[0], Endian.little);
    offset += 2;
    byteData.setInt16(offset, packet.accelRaw[1], Endian.little);
    offset += 2;
    byteData.setInt16(offset, packet.accelRaw[2], Endian.little);
    offset += 2;

    // 角度数据
    byteData.setFloat32(offset, packet.anglePitch, Endian.little);
    offset += 4;
    byteData.setFloat32(offset, packet.angleRoll, Endian.little);
    offset += 4;
    byteData.setFloat32(offset, packet.angleYaw, Endian.little);
    offset += 4;

    // 时间戳
    byteData.setUint32(offset, packet.timestamp, Endian.little);

    return byteData.buffer.asUint8List();
  }

  /// 从字节数组解析BLESegment
  static BLESegment? fromBytes(List<int> data) {
    if (data.length < 24) { // 固定字段最小长度: 2+2+6+4+4+1+1+1+1 = 24
      print('BLE数据包长度错误: ${data.length} bytes, 最小需要24 bytes');
      return null;
    }

    try {
      final uint8List = Uint8List.fromList(data);
      final byteData = ByteData.view(uint8List.buffer);
      int offset = 0;

      // 解析固定字段
      final versionType = byteData.getUint16(offset, Endian.little);
      offset += 2;

      final length = byteData.getUint16(offset, Endian.little);
      offset += 2;

      // MAC地址 6字节
      final controllerMacAddr = uint8List.sublist(offset, offset + 6);
      offset += 6;

      final timestamp = byteData.getUint32(offset, Endian.little);
      offset += 4;

      final sequenceNum = byteData.getUint32(offset, Endian.little);
      offset += 4;

      final controlSignal = byteData.getUint8(offset++);
      final commFlag = byteData.getUint8(offset++);
      final respondedSubsensorNum = byteData.getUint8(offset++);
      final checksum = byteData.getUint8(offset++);

      // 解析IMU数据包（剩余字节按32字节/个拆分）
      final List<IMUDataPacket> dataPackets = [];
      final remainingBytes = data.length - offset;
      if (remainingBytes > 0 && remainingBytes % 32 == 0) {
        while (offset < data.length) {
          final imuBytes = data.sublist(offset, offset + 32);
          final imuPacket = IMUDataPacket.fromBytes(imuBytes);
          if (imuPacket != null) {
            dataPackets.add(imuPacket);
          }
          offset += 32;
        }
      }

      // 构建对象并验证校验和
      final segment = BLESegment(
        versionType: versionType,
        length: length,
        controllerMacAddr: controllerMacAddr,
        timestamp: timestamp,
        sequenceNum: sequenceNum,
        controlSignal: controlSignal,
        commFlag: commFlag,
        respondedSubsensorNum: respondedSubsensorNum,
        checksum: checksum,
        dataPackets: dataPackets,
      );

      // 校验和验证
      if (segment.calculateChecksum() != checksum) {
        print('BLE校验和验证失败: 计算值=${segment.calculateChecksum()}, 接收值=$checksum');
        return null;
      }

      // 验证总长度
      if (segment.length != data.length) {
        print('BLE长度验证失败: 声明长度=$length, 实际长度=${data.length}');
        return null;
      }

      return segment;
    } catch (e) {
      print('BLE数据解析错误: $e');
      return null;
    }
  }

  /// 转换为字节数组（用于发送到ESP32）
  Uint8List toBytes() {
    // 计算总长度：固定24字节 + IMU数据包数量*32
    final totalLength = 24 + dataPackets.length * 32;
    final byteData = ByteData(totalLength);
    int offset = 0;

    // 写入固定字段
    byteData.setUint16(offset, versionType, Endian.little);
    offset += 2;

    byteData.setUint16(offset, totalLength, Endian.little);
    offset += 2;

    // MAC地址
    for (int i = 0; i < 6; i++) {
      byteData.setUint8(offset++, controllerMacAddr[i]);
    }

    byteData.setUint32(offset, timestamp, Endian.little);
    offset += 4;

    byteData.setUint32(offset, sequenceNum, Endian.little);
    offset += 4;

    byteData.setUint8(offset++, controlSignal);
    byteData.setUint8(offset++, commFlag);
    byteData.setUint8(offset++, respondedSubsensorNum);

    // 先留空校验和，最后计算填充
    offset += 1;

    // 写入IMU数据包
    for (var packet in dataPackets) {
      final packetBytes = _imuPacketToBytes(packet);
      for (var b in packetBytes) {
        byteData.setUint8(offset++, b);
      }
    }

    // 计算并填充校验和
    final calculatedChecksum = calculateChecksum();
    byteData.setUint8(23, calculatedChecksum); // 校验和在第24字节（索引23）

    return byteData.buffer.asUint8List();
  }

  /// 转换为字符串（调试用）
  @override
  String toString() {
    final macStr = controllerMacAddr.map((b) => b.toRadixString(16).padLeft(2, '0')).join(':');
    return 'BLESegment{'
        'versionType: 0x${versionType.toRadixString(16).padLeft(4, '0')}, '
        'length: $length, '
        'controllerMac: $macStr, '
        'timestamp: $timestamp, '
        'sequenceNum: $sequenceNum, '
        'controlSignal: 0x${controlSignal.toRadixString(16).padLeft(2, '0')}, '
        'commFlag: 0x${commFlag.toRadixString(16).padLeft(2, '0')}, '
        'respondedSubsensorNum: $respondedSubsensorNum, '
        'checksum: 0x${checksum.toRadixString(16).padLeft(2, '0')}, '
        'dataPacketsCount: ${dataPackets.length}'
        '}';
  }

  /// 构建控制指令（无IMU数据）
  static BLESegment createControlSegment({
    required List<int> controllerMacAddr,
    required int sequenceNum,
    required int controlSignal,
    required int commFlag,
    required int respondedSubsensorNum,
    int versionType = 0x0100, // 默认版本1.0
  }) {
    return BLESegment(
      versionType: versionType,
      length: 24, // 仅固定字段，无IMU数据
      controllerMacAddr: controllerMacAddr,
      timestamp: DateTime.now().microsecondsSinceEpoch ~/ 1000, // 转毫秒
      sequenceNum: sequenceNum,
      controlSignal: controlSignal,
      commFlag: commFlag,
      respondedSubsensorNum: respondedSubsensorNum,
      checksum: 0, // 会在toBytes时自动计算
      dataPackets: [],
    );
  }

  /// 创建启动设备控制信号
  /// 发送指令码：0x40 (CTRL_SIGNAL_RESET)
  static BLESegment createStartDeviceSignal(int sequenceNum) {
    return BLESegment(
      length: CtrlSignalConstants.bleSegmentDefaultLength,
      versionType: CtrlSignalConstants.versionType,
      sequenceNum: sequenceNum,
      timestamp: DateTime.now().microsecondsSinceEpoch,
      controlSignal: CtrlSignalConstants.ctrlSignalReset,
      commFlag: CtrlSignalConstants.commFlagSyn,
    );
  }

  /// 创建开始录制控制信号
  /// 发送指令码：0x04(CTRL_SIGNAL_START)
  static BLESegment createStartRecordingSignal(int sequenceNum) {
    return BLESegment(
      mainId: CtrlSignalConstants.mainControlId,
      targetId: CtrlSignalConstants.sensorId,
      versionType: CtrlSignalConstants.versionType,
      sequenceNum: sequenceNum,
      timestamp: DateTime.now().microsecondsSinceEpoch,
      controlSignal: CtrlSignalConstants.ctrlSignalStart,
      commFlag: CtrlSignalConstants.commFlagPsh,
    );
  }

  /// 创建停止录制控制信号
  /// 发送指令码：0x20 (CTRL_SIGNAL_STOP)
  static BLESegment createStopRecordingSignal(int sequenceNum) {
    return BLESegment(
      mainId: CtrlSignalConstants.mainControlId,
      targetId: CtrlSignalConstants.sensorId,
      versionType: CtrlSignalConstants.versionType,
      sequenceNum: sequenceNum,
      timestamp: DateTime.now().microsecondsSinceEpoch,
      controlSignal: CtrlSignalConstants.ctrlSignalStop,
      commFlag: CtrlSignalConstants.commFlagPsh,
    );
  }

  /// 创建暂停录制控制信号
  /// 发送指令码：0x10 (CTRL_SIGNAL_PAUSE)
  static BLESegment createPauseRecordingSignal(int sequenceNum) {
    return BLESegment(
      mainId: CtrlSignalConstants.mainControlId,
      targetId: CtrlSignalConstants.sensorId,
      versionType: CtrlSignalConstants.versionType,
      sequenceNum: sequenceNum,
      timestamp: DateTime.now().microsecondsSinceEpoch,
      controlSignal: CtrlSignalConstants.ctrlSignalPause,
      commFlag: CtrlSignalConstants.commFlagPsh,
    );
  }

  /// 创建恢复录制控制信号
  /// 发送指令码：0x08 (CTRL_SIGNAL_RESUME)
  static BLESegment createResumeRecordingSignal(int sequenceNum) {
    return BLESegment(
      mainId: CtrlSignalConstants.mainControlId,
      targetId: CtrlSignalConstants.sensorId,
      versionType: CtrlSignalConstants.versionType,
      sequenceNum: sequenceNum,
      timestamp: DateTime.now().microsecondsSinceEpoch,
      controlSignal: CtrlSignalConstants.ctrlSignalResume,
      commFlag: CtrlSignalConstants.commFlagPsh,
    );
  }

  /// 创建停止设备控制信号（紧急停止）
  /// 发送指令码：0x80 (CTRL_SIGNAL_EMERGENCY_STOP)
  static BLESegment createStopDeviceSignal(int sequenceNum) {
    return BLESegment(
      mainId: CtrlSignalConstants.mainControlId,
      targetId: CtrlSignalConstants.sensorId,
      versionType: CtrlSignalConstants.versionType,
      sequenceNum: sequenceNum,
      timestamp: DateTime.now().microsecondsSinceEpoch,
      controlSignal: CtrlSignalConstants.ctrlSignalEmergencyStop,
      commFlag: CtrlSignalConstants.commFlagRst,
    );
  }
}