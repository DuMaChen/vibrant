import 'dart:typed_data';

/// MPU9250传感器数据模型类
/// 根据传感器参数文档定义的32字节数据包结构
class MPU9250Data {
  // 1. 辅助字段（4字节）
  final int pktSeq;        // 数据包序号（0~65535）
  final int dataFlag;      // 数据状态标志
  final int sensorId;      // 传感器ID
  
  // 2. 原始寄存器数据（12字节）
  final List<int> gyroRaw;   // 陀螺仪原始值 [X, Y, Z]
  final List<int> accelRaw;  // 加速度计原始值 [X, Y, Z]
  
  // 3. 解算后角度数据（12字节）
  final double anglePitch;   // 俯仰角（度）
  final double angleRoll;    // 横滚角（度）
  final double angleYaw;     // 偏航角（度）
  
  // 4. 时间戳（4字节）
  final int timestamp;       // 系统时间戳
  
  // 接收时间（本地时间）
  final DateTime receivedTime;

  MPU9250Data({
    required this.pktSeq,
    required this.dataFlag,
    required this.sensorId,
    required this.gyroRaw,
    required this.accelRaw,
    required this.anglePitch,
    required this.angleRoll,
    required this.angleYaw,
    required this.timestamp,
    required this.receivedTime,
  });

  /// 从32字节数据包解析MPU9250数据
  /// 数据包格式（小端序）：
  /// - 包序号(2字节) + 数据标志(1字节) + 传感器ID(1字节)
  /// - 陀螺仪原始值(6字节) + 加速度计原始值(6字节)
  /// - 俯仰角(4字节) + 横滚角(4字节) + 偏航角(4字节)
  /// - 时间戳(4字节)
  static MPU9250Data? fromBytes(List<int> data) {
    if (data.length != 32) {
      print('数据包长度错误: ${data.length} bytes, 期望32 bytes');
      return null;
    }

    try {
      final uint8List = Uint8List.fromList(data);
      final byteData = ByteData.view(uint8List.buffer);
      
      // 解析辅助字段（4字节）
      final pktSeq = byteData.getUint16(0, Endian.little);
      final dataFlag = byteData.getUint8(2);
      final sensorId = byteData.getUint8(3);
      
      // 解析陀螺仪原始值（6字节）
      final gyroRaw = [
        byteData.getInt16(4, Endian.little),   // X轴
        byteData.getInt16(6, Endian.little),   // Y轴
        byteData.getInt16(8, Endian.little),   // Z轴
      ];
      
      // 解析加速度计原始值（6字节）
      final accelRaw = [
        byteData.getInt16(10, Endian.little),  // X轴
        byteData.getInt16(12, Endian.little),  // Y轴
        byteData.getInt16(14, Endian.little),  // Z轴
      ];
      
      // 解析角度数据（12字节）
      final anglePitch = byteData.getFloat32(16, Endian.little);
      final angleRoll = byteData.getFloat32(20, Endian.little);
      final angleYaw = byteData.getFloat32(24, Endian.little);
      
      // 解析时间戳（4字节）
      final timestamp = byteData.getUint32(28, Endian.little);
      
      return MPU9250Data(
        pktSeq: pktSeq,
        dataFlag: dataFlag,
        sensorId: sensorId,
        gyroRaw: gyroRaw,
        accelRaw: accelRaw,
        anglePitch: anglePitch,
        angleRoll: angleRoll,
        angleYaw: angleYaw,
        timestamp: timestamp,
        receivedTime: DateTime.now(),
      );
    } catch (e) {
      print('数据解析错误: $e');
      return null;
    }
  }

  /// 转换为字符串用于调试
  @override
  String toString() {
    return 'MPU9250Data{'
        'pktSeq: $pktSeq, '
        'sensorId: $sensorId, '
        'pitch: ${anglePitch.toStringAsFixed(2)}°, '
        'roll: ${angleRoll.toStringAsFixed(2)}°, '
        'yaw: ${angleYaw.toStringAsFixed(2)}°, '
        'timestamp: $timestamp'
        '}';
  }

  /// 转换为CSV格式字符串用于数据存储
  String toCsvString() {
    return '$pktSeq,$dataFlag,$sensorId,'
        '${gyroRaw[0]},${gyroRaw[1]},${gyroRaw[2]},'
        '${accelRaw[0]},${accelRaw[1]},${accelRaw[2]},'
        '$anglePitch,$angleRoll,$angleYaw,'
        '$timestamp,${receivedTime.millisecondsSinceEpoch}';
  }

  /// CSV文件头
  static String csvHeader() {
    return 'pktSeq,dataFlag,sensorId,'
        'gyroX,gyroY,gyroZ,'
        'accelX,accelY,accelZ,'
        'pitch,roll,yaw,'
        'timestamp,receivedTime';
  }
}

/// 角度数据点，用于图表显示
class AngleDataPoint {
  final DateTime time;
  final double pitch;
  final double roll;
  final double yaw;

  AngleDataPoint({
    required this.time,
    required this.pitch,
    required this.roll,
    required this.yaw,
  });

  factory AngleDataPoint.fromMPU9250Data(MPU9250Data data) {
    return AngleDataPoint(
      time: data.receivedTime,
      pitch: data.anglePitch,
      roll: data.angleRoll,
      yaw: data.angleYaw,
    );
  }
}