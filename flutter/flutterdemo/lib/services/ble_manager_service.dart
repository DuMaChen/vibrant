import 'dart:async';
import 'dart:io';
import 'package:flutter/foundation.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:flutterdemo/models/ble_segment.dart';
import 'package:flutterdemo/models/calibration_data.dart';

class CalibrationResult {
  final bool success;
  final List<int> failedNodes;

  const CalibrationResult({required this.success, required this.failedNodes});
}

class BleManager {
  BluetoothCharacteristic? _controlChar;
  BluetoothCharacteristic? _statusChar;
  BluetoothCharacteristic? _dataStreamChar;

  BluetoothDevice? connectedDevice;
  bool isConnected = false;
  int? negotiatedMtu;

  int _cmdSeq = 0;
  int get nextCmdSeq => ++_cmdSeq & 0xFF;

  final Map<int, Completer<BleAckData>> _pendingAcks = {};

  int _dataFrameCount = 0;
  DateTime? _lastDataTime;

  CommandResult? _lastCommandResult;
  CommandResult? get lastCommandResult => _lastCommandResult;

  BleHealthData? _lastHealthData;
  BleHealthData? get lastHealthData => _lastHealthData;

  int _activeNodeCount = 0;
  int get activeNodeCount => _activeNodeCount;

  int _esp32SysState = SysState.ESP32_STATE_NOT_INITIALIZED;
  int get esp32SysState => _esp32SysState;

  Function(BleAckData ack)? onAckReceived;
  Function(BleHealthData health)? onHealthStatus;
  Function(BleDataStreamPacket packet)? onImuData;
  Function(CommandResult result)? onCommandResultChanged;
  Function(String error)? onError;
  Function()? onDisconnected;
  Function(String log)? onCommLog;

  void _commLog(String msg) {
    debugPrint(msg);
    onCommLog?.call(msg);
  }

  Future<void> connect(BluetoothDevice device) async {
    try {
      await device.connect(timeout: const Duration(seconds: 15));
      connectedDevice = device;

      if (Platform.isAndroid) {
        try {
          negotiatedMtu = await device.requestMtu(247);
          debugPrint('MTU协商成功: $negotiatedMtu');
        } catch (e) {
          debugPrint('MTU协商失败: $e');
          negotiatedMtu = 23;
        }
      }

      final services = await device.discoverServices();

      for (BluetoothService service in services) {
        for (BluetoothCharacteristic characteristic in service.characteristics) {
          final uuidStr = characteristic.uuid.toString().toLowerCase();

          if (uuidStr == CONTROL_CHAR_UUID.toLowerCase()) {
            if (characteristic.properties.write || characteristic.properties.writeWithoutResponse) {
              _controlChar = characteristic;
            }
          } else if (uuidStr == STATUS_CHAR_UUID.toLowerCase()) {
            if (characteristic.properties.notify) {
              _statusChar = characteristic;
              await characteristic.setNotifyValue(true);
              characteristic.lastValueStream.listen(
                (value) => _onStatusReceived(value),
                onError: (error) => debugPrint('状态流错误: $error'),
              );
            }
          } else if (uuidStr == DATA_STREAM_CHAR_UUID.toLowerCase()) {
            if (characteristic.properties.notify) {
              _dataStreamChar = characteristic;
              await characteristic.setNotifyValue(true);
              characteristic.lastValueStream.listen(
                (value) => _onDataStreamReceived(value),
                onError: (error) => debugPrint('数据流错误: $error'),
              );
            }
          }
        }
      }

      if (_controlChar == null) {
        throw Exception('未找到控制特征');
      }
      if (_statusChar == null) {
        throw Exception('未找到状态特征');
      }
      if (_dataStreamChar == null) {
        throw Exception('未找到数据流特征');
      }

      isConnected = true;

      device.connectionState.listen((state) {
        if (state == BluetoothConnectionState.disconnected) {
          _handleDisconnection();
        }
      });

      await Future.delayed(const Duration(milliseconds: 300));
      _commLog('BLE连接就绪, MTU=${negotiatedMtu ?? "默认"}');
    } catch (e) {
      debugPrint('连接失败: $e');
      await disconnect();
      rethrow;
    }
  }

  void _handleDisconnection() {
    isConnected = false;

    for (final completer in _pendingAcks.values) {
      if (!completer.isCompleted) {
        completer.completeError('断开连接');
      }
    }
    _pendingAcks.clear();

    _lastCommandResult = CommandResult(
      cmdType: _lastCommandResult?.cmdType ?? 0,
      cmdSeq: _lastCommandResult?.cmdSeq ?? 0,
      status: CommandStatus.idle,
      timestamp: DateTime.now(),
    );
    onCommandResultChanged?.call(_lastCommandResult!);

    onDisconnected?.call();
  }

  Future<void> disconnect() async {
    for (final completer in _pendingAcks.values) {
      if (!completer.isCompleted) {
        completer.completeError('断开连接');
      }
    }
    _pendingAcks.clear();

    try {
      if (_statusChar != null) await _statusChar!.setNotifyValue(false);
    } catch (_) {}
    try {
      if (_dataStreamChar != null) await _dataStreamChar!.setNotifyValue(false);
    } catch (_) {}

    if (connectedDevice != null) {
      try {
        await connectedDevice!.disconnect();
      } catch (_) {}
    }

    _cleanup();
  }

  void _cleanup() {
    connectedDevice = null;
    _controlChar = null;
    _statusChar = null;
    _dataStreamChar = null;
    isConnected = false;
    negotiatedMtu = null;
    _cmdSeq = 0;
    _activeNodeCount = 0;
    _lastHealthData = null;
    _esp32SysState = SysState.ESP32_STATE_NOT_INITIALIZED;
  }

  Future<BleAckData> sendCommand(
    int cmdType, {
    List<int> params = const [0, 0, 0, 0],
    Duration timeout = const Duration(seconds: 5),
  }) async {
    if (!isConnected || _controlChar == null) {
      throw Exception('未连接');
    }

    final seq = nextCmdSeq;
    final packet = BleControlPacket(
      cmdType: cmdType,
      cmdSeq: seq,
      flutterTime: DateTime.now().millisecondsSinceEpoch & 0xFFFFFFFF,
      params: params,
    );

    _lastCommandResult = CommandResult(
      cmdType: cmdType,
      cmdSeq: seq,
      status: CommandStatus.pending,
      timestamp: DateTime.now(),
    );
    onCommandResultChanged?.call(_lastCommandResult!);

    final completer = Completer<BleAckData>();
    _pendingAcks[seq] = completer;

    try {
      final data = packet.toBytes();
      final canWriteNr = _controlChar!.properties.writeWithoutResponse;
      await _controlChar!.write(data.toList(), withoutResponse: canWriteNr);

      _commLog('→ 发送[0x${cmdType.toRadixString(16)}] seq=$seq (${_cmdTypeName(cmdType)})');

      final ack = await completer.future.timeout(
        timeout,
        onTimeout: () {
          _pendingAcks.remove(seq);
          _lastCommandResult = CommandResult(
            cmdType: cmdType,
            cmdSeq: seq,
            status: CommandStatus.timeout,
            timestamp: DateTime.now(),
          );
          onCommandResultChanged?.call(_lastCommandResult!);
          throw TimeoutException('命令确认超时 (seq=$seq)');
        },
      );

      final status = ack.isSuccess
          ? CommandStatus.success
          : (ack.isConflict ? CommandStatus.conflict : CommandStatus.failed);

      if (cmdType == CmdType.CTRL_SIGNAL_RESUME ||
          cmdType == CmdType.CTRL_SIGNAL_CALIBRATE ||
          cmdType == CmdType.CTRL_SIGNAL_SYNC) {
        if (ack.isFailed) {
          _commLog('← ACK(NAK): ${ack.cmdTypeName} - 固件未实现，视为已接收');
        }
      }

      _lastCommandResult = CommandResult(
        cmdType: cmdType,
        cmdSeq: seq,
        status: status,
        timestamp: DateTime.now(),
      );
      onCommandResultChanged?.call(_lastCommandResult!);

      _commLog('← ACK: ${ack.resultText} seq=${ack.ackCmdSeq}(原seq=${ack.originalCmdSeq})');
      return ack;
    } catch (e) {
      _pendingAcks.remove(seq);
      if (e is! TimeoutException) {
        _lastCommandResult = CommandResult(
          cmdType: cmdType,
          cmdSeq: seq,
          status: CommandStatus.failed,
          timestamp: DateTime.now(),
        );
        onCommandResultChanged?.call(_lastCommandResult!);
      }
      rethrow;
    }
  }

  Future<void> sendCommandAsync(int cmdType, {List<int> params = const [0, 0, 0, 0]}) async {
    if (!isConnected || _controlChar == null) return;

    final packet = BleControlPacket(
      cmdType: cmdType,
      cmdSeq: 0,
      params: params,
    );

    await _controlChar!.write(
      packet.toBytes().toList(),
      withoutResponse: true,
    );
  }

  void _onStatusReceived(List<int> value) {
    if (value.isEmpty) return;

    try {
      final type = value[0];
      final payload = value.sublist(1);

      switch (type) {
        case StatusType.BLE_NOTIFY_ACK:
          if (payload.length < 2) {
            _commLog('← ACK包过短: ${value.length}字节');
            return;
          }
          final ack = BleAckData.fromBytes(payload);

          var completer = _pendingAcks.remove(ack.originalCmdSeq);
          if (completer == null && ack.ackCmdSeq != ack.originalCmdSeq) {
            completer = _pendingAcks.remove(ack.ackCmdSeq);
          }

          if (completer != null && !completer.isCompleted) {
            completer.complete(ack);
          } else {
            _commLog('← 未匹配ACK: ackSeq=${ack.ackCmdSeq}, origSeq=${ack.originalCmdSeq}, pending=${_pendingAcks.keys.toList()}');
          }

          onAckReceived?.call(ack);
          break;

        case StatusType.BLE_NOTIFY_STATUS:
          if (payload.length < 2) return;
          final health = BleHealthData.fromBytes(payload);
          _lastHealthData = health;
          _activeNodeCount = health.activeNodes;
          _esp32SysState = health.sysState;
          _commLog('← 健康: ${health.sysStateText}, 节点=${health.activeNodes}');
          onHealthStatus?.call(health);
          break;

        default:
          if (BleDataStreamPacket.looksLikeImuData(value)) {
            _commLog('← Status特征收到IMU数据(固件Bug:误发至Status), ${value.length}字节');
            _tryParseImuData(value);
          } else {
            _commLog('← 未知状态类型: 0x${type.toRadixString(16)}, 长度=${value.length}');
          }
      }
    } catch (e) {
      debugPrint('状态解析错误: $e');
      if (BleDataStreamPacket.looksLikeImuData(value)) {
        _tryParseImuData(value);
      }
    }
  }

  void _tryParseImuData(List<int> value) {
    try {
      final packet = BleDataStreamPacket.fromBytes(value);
      _dataFrameCount += packet.frameCount;
      final now = DateTime.now();
      if (_lastDataTime != null) {
        final interval = now.difference(_lastDataTime!).inMilliseconds;
        if (interval >= 1000) {
          _commLog('数据流: $_dataFrameCount frames/sec');
          _dataFrameCount = 0;
        }
      }
      _lastDataTime = now;
      onImuData?.call(packet);
    } catch (e) {
      debugPrint('IMU数据解析错误: $e');
    }
  }

  void _onDataStreamReceived(List<int> value) {
    if (value.isEmpty) return;

    try {
      final packet = BleDataStreamPacket.fromBytes(value);

      _dataFrameCount += packet.frameCount;
      final now = DateTime.now();
      if (_lastDataTime != null) {
        final interval = now.difference(_lastDataTime!).inMilliseconds;
        if (interval >= 1000) {
          _commLog('数据流: $_dataFrameCount frames/sec');
          _dataFrameCount = 0;
        }
      }
      _lastDataTime = now;

      onImuData?.call(packet);
    } catch (e) {
      debugPrint('数据流解析错误: $e');
    }
  }

  String _cmdTypeName(int cmdType) {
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

  Future<bool> startRecording() async {
    try {
      final ack = await sendCommand(CmdType.CTRL_SIGNAL_START);
      return ack.isSuccess;
    } on TimeoutException {
      return false;
    }
  }

  Future<bool> stopRecording() async {
    try {
      final ack = await sendCommand(CmdType.CTRL_SIGNAL_STOP);
      return ack.isSuccess;
    } on TimeoutException {
      return false;
    }
  }

  Future<bool> pauseRecording() async {
    try {
      final ack = await sendCommand(CmdType.CTRL_SIGNAL_PAUSE);
      return ack.isSuccess;
    } on TimeoutException {
      return false;
    }
  }

  Future<bool> resumeRecording() async {
    try {
      await sendCommand(CmdType.CTRL_SIGNAL_RESUME);
      return true;
    } on TimeoutException {
      return false;
    }
  }

  Future<bool> emergencyStop() async {
    try {
      final ack = await sendCommand(CmdType.CTRL_SIGNAL_EMERGENCY_STOP);
      return ack.isSuccess;
    } on TimeoutException {
      return false;
    }
  }

  Future<bool> resetDevice() async {
    try {
      final ack = await sendCommand(CmdType.CTRL_SIGNAL_RESET);
      return ack.isSuccess;
    } on TimeoutException {
      return false;
    }
  }

  CalibrationData? _calibrationData;
  CalibrationData? get calibrationData => _calibrationData;

  bool _correctionEnabled = false;
  bool get correctionEnabled => _correctionEnabled;

  Future<CalibrationResult> calibrateOnly() async {
    try {
      if (!isConnected) {
        _commLog('校准失败: 未连接设备');
        return CalibrationResult(success: false, failedNodes: []);
      }

      final ack = await sendCommand(CmdType.CTRL_SIGNAL_CALIBRATE);
      if (ack.isSuccess) {
        _commLog('ESP32校准命令已确认, 等待STM32校准帧...');
      } else if (ack.isFailed) {
        _commLog('ESP32校准命令NAK, 固件可能未实现, 继续等待校准帧');
      }

      final referenceFrames = await _collectCalibrationFrames(
        timeout: const Duration(seconds: 10),
      );

      final failedNodes = <int>[];
      if (_activeNodeCount > 0) {
        for (int i = 1; i <= _activeNodeCount; i++) {
          if (!referenceFrames.containsKey(i)) {
            failedNodes.add(i);
          }
        }
      }

      final success = referenceFrames.isNotEmpty;
      if (success) {
        _calibrationData = CalibrationData(
          referenceFrames: referenceFrames,
          calibratedAt: DateTime.now(),
          posture: '双手自然下垂，掌心贴大腿',
        );
        _commLog('校准完成: ${referenceFrames.length}个节点基准数据已缓存');
      } else {
        _commLog('校准失败: 未收到任何校准帧');
      }

      return CalibrationResult(success: success, failedNodes: failedNodes);
    } on TimeoutException {
      _commLog('校准超时');
      return CalibrationResult(success: false, failedNodes: []);
    } catch (e) {
      _commLog('校准异常: $e');
      return CalibrationResult(success: false, failedNodes: []);
    }
  }

  Future<CalibrationResult> calibrateAndStart() async {
    final result = await calibrateOnly();
    if (result.success) {
      await Future.delayed(const Duration(milliseconds: 200));
      _correctionEnabled = true;
      await sendCommand(CmdType.CTRL_SIGNAL_START);
      _commLog('校准完成, 已发送START命令');
    }
    return result;
  }

  Future<CalibrationResult> calibrateAndResume() async {
    final result = await calibrateOnly();
    if (result.success) {
      await Future.delayed(const Duration(milliseconds: 200));
      _correctionEnabled = true;
      await sendCommand(CmdType.CTRL_SIGNAL_RESUME);
      _commLog('校准完成, 已发送RESUME命令');
    }
    return result;
  }

  void enableCorrection(bool enabled) {
    _correctionEnabled = enabled && _calibrationData != null;
  }

  IMUDataFrame consumeFrame(IMUDataFrame raw) {
    if (!_correctionEnabled || _calibrationData == null) return raw;
    final corrected = _calibrationData!.applyCalibration(raw);
    return corrected;
  }

  Future<Map<int, IMUDataFrame>> _collectCalibrationFrames({
    Duration timeout = const Duration(seconds: 10),
  }) async {
    final completer = Completer<Map<int, IMUDataFrame>>();
    final tempData = <int, IMUDataFrame>{};

    final originalCallback = onImuData;

    onImuData = (BleDataStreamPacket packet) {
      for (final frame in packet.frames) {
        if (frame.isCalibrationFrame && frame.isCalibrationSuccess) {
          tempData[frame.nodeId] = frame;
        }
      }
      if (_activeNodeCount > 0 && tempData.length >= _activeNodeCount) {
        if (!completer.isCompleted) {
          completer.complete(Map<int, IMUDataFrame>.from(tempData));
        }
      }
      originalCallback?.call(packet);
    };

    try {
      return await completer.future.timeout(
        timeout,
        onTimeout: () {
          if (tempData.isNotEmpty) return Map<int, IMUDataFrame>.from(tempData);
          return {};
        },
      );
    } finally {
      onImuData = originalCallback;
    }
  }

  IMUDataFrame? applyCalibration(IMUDataFrame frame) {
    if (_calibrationData == null) return null;
    return _calibrationData!.applyCalibration(frame);
  }

  Future<bool> syncTime() async {
    try {
      await sendCommand(CmdType.CTRL_SIGNAL_SYNC);
      return true;
    } on TimeoutException {
      return false;
    }
  }
}
