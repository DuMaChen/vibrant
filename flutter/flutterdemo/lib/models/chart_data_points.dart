import 'ble_segment.dart';

class QuatDataPoint {
  final DateTime time;
  final double w;
  final double x;
  final double y;
  final double z;
  final int nodeId;

  QuatDataPoint({
    required this.time,
    required this.w,
    required this.x,
    required this.y,
    required this.z,
    required this.nodeId,
  });

  factory QuatDataPoint.fromIMUDataFrame(IMUDataFrame frame) {
    return QuatDataPoint(
      time: DateTime.now(),
      w: frame.quat.w,
      x: frame.quat.x,
      y: frame.quat.y,
      z: frame.quat.z,
      nodeId: frame.nodeId,
    );
  }
}

class LinearAccDataPoint {
  final DateTime time;
  final double x;
  final double y;
  final double z;
  final int nodeId;

  LinearAccDataPoint({
    required this.time,
    required this.x,
    required this.y,
    required this.z,
    required this.nodeId,
  });

  factory LinearAccDataPoint.fromIMUDataFrame(IMUDataFrame frame) {
    return LinearAccDataPoint(
      time: DateTime.now(),
      x: frame.linearAcc[0],
      y: frame.linearAcc[1],
      z: frame.linearAcc[2],
      nodeId: frame.nodeId,
    );
  }
}

class AccelRawDataPoint {
  final DateTime time;
  final double x;
  final double y;
  final double z;
  final int nodeId;

  AccelRawDataPoint({
    required this.time,
    required this.x,
    required this.y,
    required this.z,
    required this.nodeId,
  });

  factory AccelRawDataPoint.fromIMUDataFrame(IMUDataFrame frame) {
    return AccelRawDataPoint(
      time: DateTime.now(),
      x: frame.accel[0] / 1000.0,
      y: frame.accel[1] / 1000.0,
      z: frame.accel[2] / 1000.0,
      nodeId: frame.nodeId,
    );
  }
}

class GyroRawDataPoint {
  final DateTime time;
  final double x;
  final double y;
  final double z;
  final int nodeId;

  GyroRawDataPoint({
    required this.time,
    required this.x,
    required this.y,
    required this.z,
    required this.nodeId,
  });

  factory GyroRawDataPoint.fromIMUDataFrame(IMUDataFrame frame) {
    return GyroRawDataPoint(
      time: DateTime.now(),
      x: frame.gyro[0],
      y: frame.gyro[1],
      z: frame.gyro[2],
      nodeId: frame.nodeId,
    );
  }
}
