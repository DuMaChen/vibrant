import 'ble_segment.dart';

class CalibrationData {
  final Map<int, IMUDataFrame> referenceFrames;
  final DateTime calibratedAt;
  final String posture;

  CalibrationData({
    required this.referenceFrames,
    required this.calibratedAt,
    this.posture = '双手自然下垂，掌心贴大腿',
  });

  IMUDataFrame applyCalibration(IMUDataFrame currentFrame) {
    final refFrame = referenceFrames[currentFrame.nodeId];
    if (refFrame == null) return currentFrame;

    final qRefInv = refFrame.quat.conjugate().normalize();
    final qCalibrated = currentFrame.quat.multiply(qRefInv).normalize();

    return IMUDataFrame(
      nodeId: currentFrame.nodeId,
      seqNum: currentFrame.seqNum,
      accel: currentFrame.accel,
      gyro: currentFrame.gyro,
      linearAcc: currentFrame.linearAcc,
      quat: qCalibrated,
      localTimeDelta: currentFrame.localTimeDelta,
    );
  }

  String toCsvRow() {
    final buf = StringBuffer();
    buf.write('CALIBRATION,');
    buf.write('${calibratedAt.millisecondsSinceEpoch},');
    buf.write('$posture,');
    buf.write('${referenceFrames.length}');
    for (final entry in referenceFrames.entries) {
      final f = entry.value;
      buf.write(',${entry.key}');
      buf.write(',${f.quat.w},${f.quat.x},${f.quat.y},${f.quat.z}');
      buf.write(',${f.accel[0]},${f.accel[1]},${f.accel[2]}');
      buf.write(',${f.gyro[0]},${f.gyro[1]},${f.gyro[2]}');
      buf.write(',${f.linearAcc[0]},${f.linearAcc[1]},${f.linearAcc[2]}');
    }
    return buf.toString();
  }

  static CalibrationData? fromCsvLine(String line) {
    try {
      final parts = line.split(',');
      if (parts.isEmpty || parts[0] != 'CALIBRATION') return null;

      final calibratedAt = DateTime.fromMillisecondsSinceEpoch(int.parse(parts[1]));
      final posture = parts[2];
      final nodeCount = int.parse(parts[3]);

      final referenceFrames = <int, IMUDataFrame>{};
      int offset = 4;
      for (int i = 0; i < nodeCount && offset + 13 <= parts.length; i++) {
        final nodeId = int.parse(parts[offset]);
        final quat = ImuQuaternion(
          double.parse(parts[offset + 1]),
          double.parse(parts[offset + 2]),
          double.parse(parts[offset + 3]),
          double.parse(parts[offset + 4]),
        );
        final accel = [
          double.parse(parts[offset + 5]),
          double.parse(parts[offset + 6]),
          double.parse(parts[offset + 7]),
        ];
        final gyro = [
          double.parse(parts[offset + 8]),
          double.parse(parts[offset + 9]),
          double.parse(parts[offset + 10]),
        ];
        final linearAcc = [
          double.parse(parts[offset + 11]),
          double.parse(parts[offset + 12]),
          double.parse(parts[offset + 13]),
        ];
        referenceFrames[nodeId] = IMUDataFrame(
          nodeId: nodeId,
          seqNum: 0,
          accel: accel,
          gyro: gyro,
          linearAcc: linearAcc,
          quat: quat,
          localTimeDelta: 0,
        );
        offset += 14;
      }

      return CalibrationData(
        referenceFrames: referenceFrames,
        calibratedAt: calibratedAt,
        posture: posture,
      );
    } catch (e) {
      return null;
    }
  }
}
