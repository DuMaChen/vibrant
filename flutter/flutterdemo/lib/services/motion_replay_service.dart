import 'dart:io';
import 'package:flutter/foundation.dart';
import 'package:path_provider/path_provider.dart';
import '../models/ble_segment.dart';
import '../models/calibration_data.dart';
import '../models/stickman_pose.dart';

class MotionRecording {
  final CalibrationData? calibration;
  final List<ImuDataFrame> frames;
  final DateTime startTime;
  final DateTime endTime;
  final int activeNodeCount;

  MotionRecording({
    this.calibration,
    required this.frames,
    required this.startTime,
    required this.endTime,
    required this.activeNodeCount,
  });

  static Future<MotionRecording> fromCsvFile(String filePath) async {
    final file = File(filePath);
    final lines = await file.readAsLines();

    CalibrationData? calibration;
    final frames = <ImuDataFrame>[];

    for (final line in lines) {
      final trimmed = line.trim();
      if (trimmed.isEmpty || trimmed.startsWith('#')) continue;

      if (trimmed.startsWith('CALIBRATION,')) {
        calibration = CalibrationData.fromCsvLine(trimmed);
        continue;
      }

      if (trimmed.startsWith('nodeId,') || trimmed.startsWith('pktSeq,')) continue;

      final frame = ImuDataFrame.fromCsvLine(trimmed);
      if (frame != null) {
        if (calibration != null) {
          frames.add(calibration.applyCalibration(frame));
        } else {
          frames.add(frame);
        }
      }
    }

    final nodeIds = frames.map((f) => f.nodeId).toSet();

    return MotionRecording(
      calibration: calibration,
      frames: frames,
      startTime: frames.isNotEmpty
          ? DateTime.fromMillisecondsSinceEpoch(frames.first.localTimeDelta)
          : DateTime.now(),
      endTime: frames.isNotEmpty
          ? DateTime.fromMillisecondsSinceEpoch(frames.last.localTimeDelta)
          : DateTime.now(),
      activeNodeCount: nodeIds.length,
    );
  }

  List<StickmanPose> toStickmanPoses() {
    if (frames.isEmpty) return [];

    final nodeIds = frames.map((f) => f.nodeId).toSet().toList()..sort();
    final leftNodeId = nodeIds.isNotEmpty ? nodeIds.first : 1;
    final rightNodeId = nodeIds.length > 1 ? nodeIds[1] : leftNodeId;

    final timeGroups = <int, Map<int, ImuDataFrame>>{};
    int cumulativeTime = 0;

    for (final frame in frames) {
      cumulativeTime += frame.localTimeDelta;
      timeGroups.putIfAbsent(cumulativeTime, () => {});
      timeGroups[cumulativeTime]![frame.nodeId] = frame;
    }

    return timeGroups.entries.map((entry) {
      final nodeData = entry.value;
      return StickmanPose(
        leftWristQuat: nodeData[leftNodeId]?.quat ?? ImuQuaternion.identity(),
        rightWristQuat: nodeData[rightNodeId]?.quat ?? ImuQuaternion.identity(),
        timestamp: Duration(milliseconds: entry.key),
      );
    }).toList();
  }
}

class MotionReplayService {
  static Future<List<StickmanPose>?> loadFromCsv(String filePath) async {
    try {
      final recording = await MotionRecording.fromCsvFile(filePath);
      return recording.toStickmanPoses();
    } catch (e) {
      debugPrint('加载运动数据失败: $e');
      return null;
    }
  }

  static Future<List<File>> getRecordingFiles() async {
    try {
      Directory appDocDir;
      try {
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        appDocDir = await getApplicationSupportDirectory();
      }

      final dataDir = Directory('${appDocDir.path}/multisensor_recordings');
      if (!await dataDir.exists()) return [];

      final files = await dataDir
          .list()
          .where((entity) => entity is File && entity.path.endsWith('.csv'))
          .map((entity) => entity as File)
          .toList();

      files.sort((a, b) =>
          b.lastAccessedSync().compareTo(a.lastAccessedSync()));

      return files;
    } catch (e) {
      debugPrint('获取录制文件失败: $e');
      return [];
    }
  }
}
