import 'dart:typed_data';

/// MPU9250传感器数据模型类
/// 根据传感器参数文档定义的32字节数据包结构
class IMUDataPacket {
  // 转换系数定义（基于C代码中的实际转换逻辑）
  static const double ACCEL_CONVERSION_FACTOR = 32.768 / 4.0; // 加速度转换系数
  static const double GYRO_CONVERSION_FACTOR = 32768.0 / 1000.0; // 陀螺仪转换系数

  // 1. 辅助字段（4字节）
  final int pktSeq; // 数据包序号（0~65535）
  final int dataFlag; // 数据状态标志
  final int sensorId; // 传感器ID

  // 2. 原始寄存器数据（12字节）
  final List<int> gyroRaw; // 陀螺仪原始值 [X, Y, Z]
  final List<int> accelRaw; // 加速度计原始值 [X, Y, Z]

  // 3. 解算后角度数据（12字节）
  final double anglePitch; // 俯仰角（度）
  final double angleRoll; // 横滚角（度）
  final double angleYaw; // 偏航角（度）

  // 4. 时间戳（4字节）
  final int timestamp; // 系统时间戳

  // 接收时间（本地时间）
  final DateTime receivedTime;

  // 转换后的物理值
  late final List<double> accelMg; // 加速度计mg值 [X, Y, Z]
  late final List<double> gyroDps; // 陀螺仪dps值 [X, Y, Z]

  IMUDataPacket({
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
  }) {
    // 计算转换后的物理值
    accelMg = _convertAccelToMg(accelRaw);
    gyroDps = _convertGyroToDps(gyroRaw);
  }

  /// 将原始加速度值转换为mg单位
  /// 基于C代码: accel_mg[x] = (float)(d.accel_data[x] * 4.0f) / 32.768f
  static List<double> _convertAccelToMg(List<int> rawValues) {
    return rawValues.map((raw) => (raw * 4.0) / 32.768).toList();
  }

  /// 将原始陀螺仪值转换为dps单位
  /// 基于C代码: gyro_dps[x] = (float)(d.gyro_data[x] * 1000.0f) / 32768.0f
  static List<double> _convertGyroToDps(List<int> rawValues) {
    return rawValues.map((raw) => (raw * 1000.0) / 32768.0).toList();
  }

  /// 反函数：将mg值转换回原始加速度值
  static int mgToRawAccel(double mg) {
    return (mg * ACCEL_CONVERSION_FACTOR).round();
  }

  /// 反函数：将dps值转换回原始陀螺仪值
  static int dpsToRawGyro(double dps) {
    return (dps * GYRO_CONVERSION_FACTOR).round();
  }

  /// 从32字节数据包解析MPU9250数据
  static IMUDataPacket? fromBytes(List<int> data) {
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

      return IMUDataPacket(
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
        'accel(mg): [${accelMg[0].toStringAsFixed(2)}, ${accelMg[1].toStringAsFixed(2)}, ${accelMg[2].toStringAsFixed(2)}], '
        'gyro(dps): [${gyroDps[0].toStringAsFixed(2)}, ${gyroDps[1].toStringAsFixed(2)}, ${gyroDps[2].toStringAsFixed(2)}], '
        'pitch: ${anglePitch.toStringAsFixed(2)}°, '
        'roll: ${angleRoll.toStringAsFixed(2)}°, '
        'yaw: ${angleYaw.toStringAsFixed(2)}°, '
        'timestamp: $timestamp'
        '}';
  }

  /// 转换为CSV格式字符串用于数据存储
  /// 包含原始值和转换后的物理值
  String toCsvString() {
    return '$pktSeq,$dataFlag,$sensorId,'
        '${gyroRaw[0]},${gyroRaw[1]},${gyroRaw[2]},'
        '${accelRaw[0]},${accelRaw[1]},${accelRaw[2]},'
        '${gyroDps[0].toStringAsFixed(3)},${gyroDps[1].toStringAsFixed(3)},${gyroDps[2].toStringAsFixed(3)},'
        '${accelMg[0].toStringAsFixed(3)},${accelMg[1].toStringAsFixed(3)},${accelMg[2].toStringAsFixed(3)},'
        '$anglePitch,$angleRoll,$angleYaw,'
        '$timestamp,${receivedTime.millisecondsSinceEpoch}';
  }

  /// CSV文件头
  static String csvHeader() {
    return 'pktSeq,dataFlag,sensorId,'
        'gyroX_raw,gyroY_raw,gyroZ_raw,'
        'accelX_raw,accelY_raw,accelZ_raw,'
        'gyroX_dps,gyroY_dps,gyroZ_dps,'
        'accelX_mg,accelY_mg,accelZ_mg,'
        'pitch,roll,yaw,'
        'timestamp,receivedTime';
  }
}

/// 加速度数据点，用于图表显示
class AccelDataPoint {
  final DateTime time;
  final double x; // mg
  final double y; // mg
  final double z; // mg

  AccelDataPoint({
    required this.time,
    required this.x,
    required this.y,
    required this.z,
  });

  factory AccelDataPoint.fromMPU9250Data(IMUDataPacket data) {
    return AccelDataPoint(
      time: data.receivedTime,
      x: data.accelMg[0],
      y: data.accelMg[1],
      z: data.accelMg[2],
    );
  }
}

/// 陀螺仪数据点，用于图表显示
class GyroDataPoint {
  final DateTime time;
  final double x; // dps
  final double y; // dps
  final double z; // dps

  GyroDataPoint({
    required this.time,
    required this.x,
    required this.y,
    required this.z,
  });

  factory GyroDataPoint.fromMPU9250Data(IMUDataPacket data) {
    return GyroDataPoint(
      time: data.receivedTime,
      x: data.gyroDps[0],
      y: data.gyroDps[1],
      z: data.gyroDps[2],
    );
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

  factory AngleDataPoint.fromMPU9250Data(IMUDataPacket data) {
    return AngleDataPoint(
      time: data.receivedTime,
      pitch: data.anglePitch,
      roll: data.angleRoll,
      yaw: data.angleYaw,
    );
  }
}