import 'package:flutterdemo/models/ctrl_signal.dart';
import 'package:flutterdemo/models/imu_data_packet.dart';
import 'package:flutterdemo/models/ble_segment.dart';
import 'dart:async';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';

class BleManager {
  // 特征引用
  BluetoothCharacteristic? _controlChar;
  BluetoothCharacteristic? _statusChar;
  BluetoothCharacteristic? _dataStreamChar;

  // 状态
  BluetoothDevice? connectedDevice;
  bool isConnected = false;
  int? negotiatedMtu;

  // 指令序列号管理
  int _cmdSeq = 0;
  int get nextCmdSeq => ++_cmdSeq & 0xFF; // 0-255循环

  // 待确认的指令映射（用于ACK匹配）
  final Map<int, Completer<BleAckData>> _pendingAcks = {};

  // 数据流统计
  int _dataFrameCount = 0;
  DateTime? _lastDataTime;

  // 回调接口（供UI层实现）
  Function(BleAckData ack)? onAckReceived;
  Function(BleHealthData health)? onHealthStatus;
  Function(BleDataStreamPacket packet)? onImuData;
  Function(String error)? onError;
  Function()? onDisconnected;

  // ==================== 连接管理 ====================

  Future<void> connect(BluetoothDevice device) async {
    try {
      // 1. 连接
      await device.connect(timeout: Duration(seconds: 15));
      connectedDevice = device;

      // 2. 请求最大MTU（必须在发现服务前）
      try {
        negotiatedMtu = await device.requestMtu(517);
        print('✓ MTU协商成功: $negotiatedMtu');
      } catch (e) {
        print('⚠ MTU协商失败，使用默认23: $e');
        negotiatedMtu = 23;
      }

      // 3. 发现服务
      final services = await device.discoverServices();
      bool foundService = false;

      for (final service in services) {
        if (service.uuid.toString().toLowerCase() == SERVICE_UUID.toLowerCase()) {
          foundService = true;

          for (final char in service.characteristics) {
            final uuid = char.uuid.toString().toLowerCase();

            // 控制特征（Write）
            if (uuid == CONTROL_CHAR_UUID.toLowerCase()) {
              _controlChar = char;
              print('✓ 控制特征绑定: ${char.properties}');
            }
            // 状态特征（Notify）
            else if (uuid == STATUS_CHAR_UUID.toLowerCase()) {
              _statusChar = char;
              if (char.properties.notify) {
                await char.setNotifyValue(true);
                char.lastValueStream.listen(
                  _onStatusReceived,
                  onError: (e) => onError?.call('状态流错误: $e'),
                );
                print('✓ 状态通知已启用');
              }
            }
            // 数据流特征（Notify）
            else if (uuid == DATA_STREAM_CHAR_UUID.toLowerCase()) {
              _dataStreamChar = char;
              if (char.properties.notify) {
                await char.setNotifyValue(true);
                char.lastValueStream.listen(
                  _onDataStreamReceived,
                  onError: (e) => onError?.call('数据流错误: $e'),
                );
                print('✓ 数据流通知已启用');
              }
            }
          }
          break;
        }
      }

      // 4. 验证
      if (!foundService) throw Exception('未找到服务 $SERVICE_UUID');
      if (_controlChar == null) throw Exception('未找到控制特征');
      if (_statusChar == null) throw Exception('未找到状态特征');
      if (_dataStreamChar == null) throw Exception('未找到数据流特征');

      // 5. 监听断开
      device.connectionState.listen((state) {
        if (state == BluetoothConnectionState.disconnected) {
          _cleanup();
          onDisconnected?.call();
        }
      });

      isConnected = true;
      print('✓ 连接完成，准备就绪');

    } catch (e) {
      await disconnect();
      throw e;
    }
  }

  Future<void> disconnect() async {
    // 取消所有待处理的ACK
    for (final completer in _pendingAcks.values) {
      if (!completer.isCompleted) {
        completer.completeError('断开连接');
      }
    }
    _pendingAcks.clear();

    // 关闭通知
    if (_statusChar != null) await _statusChar!.setNotifyValue(false);
    if (_dataStreamChar != null) await _dataStreamChar!.setNotifyValue(false);

    // 断开
    if (connectedDevice != null) {
      await connectedDevice!.disconnect();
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
  }

  // ==================== 发送控制命令 ====================

  /// 发送控制命令（带ACK确认，超时500ms）
  Future<BleAckData> sendCommand(
      int cmdType, {
        List<int> params = const [0, 0, 0, 0],
        Duration timeout = const Duration(milliseconds: 500),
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

    // 创建ACK等待器
    final completer = Completer<BleAckData>();
    _pendingAcks[seq] = completer;

    try {
      // 发送（小数据用有响应，大数据用无响应）
      final data = packet.toBytes();
      final useResponse = data.length <= 20;

      await _controlChar!.write(
        data.toList(),
        withoutResponse: !useResponse,
      );

      print('→ 发送命令[${cmdType.toRadixString(16)}] seq=$seq');

      // 等待ACK或超时
      final ack = await completer.future.timeout(
        timeout,
        onTimeout: () {
          _pendingAcks.remove(seq);
          throw TimeoutException('命令确认超时 (seq=$seq)');
        },
      );

      print('← 收到ACK: ${ack.resultText}');
      return ack;

    } catch (e) {
      _pendingAcks.remove(seq);
      rethrow;
    }
  }

  /// 发送命令（不等待ACK，用于非关键命令）
  Future<void> sendCommandAsync(int cmdType, {List<int> params = const [0, 0, 0, 0]}) async {
    if (!isConnected || _controlChar == null) return;

    final packet = BleControlPacket(
      cmdType: cmdType,
      cmdSeq: 0, // 异步命令seq=0，ESP32不回复ACK
      params: params,
    );

    await _controlChar!.write(
      packet.toBytes().toList(),
      withoutResponse: true, // 强制无响应，最快
    );
  }

  // ==================== 接收回调 ====================

  /// 处理状态特征通知（ACK + 健康状态）
  void _onStatusReceived(List<int> value) {
    if (value.isEmpty) return;

    try {
      final type = value[0];
      final payload = value.sublist(1);

      switch (type) {
        case StatusType.BLE_NOTIFY_ACK:
        // 解析ACK
          final ack = BleAckData.fromBytes(payload);

          // 匹配待确认的指令
          final completer = _pendingAcks.remove(ack.ackCmdSeq);
          if (completer != null && !completer.isCompleted) {
            completer.complete(ack);
          } else {
            // 可能是延迟ACK或重复ACK
            print('⚠ 收到未匹配的ACK: seq=${ack.ackCmdSeq}');
          }

          onAckReceived?.call(ack);
          break;

        case StatusType.BLE_NOTIFY_STATUS:
        // 解析健康状态
          final health = BleHealthData.fromBytes(payload);
          print('♥ 健康状态: ${health.sysStateText}, 节点数: ${health.activeNodes}');
          onHealthStatus?.call(health);
          break;

        default:
          print('⚠ 未知状态类型: $type');
      }
    } catch (e) {
      print('状态解析错误: $e');
      onError?.call('状态解析错误: $e');
    }
  }

  /// 处理数据流特征通知（高频IMU数据）
  void _onDataStreamReceived(List<int> value) {
    if (value.isEmpty) return;

    try {
      final packet = BleDataStreamPacket.fromBytes(value);

      // 统计
      _dataFrameCount += packet.frameCount;
      final now = DateTime.now();
      if (_lastDataTime != null) {
        final interval = now.difference(_lastDataTime!).inMilliseconds;
        if (interval >= 1000) {
          print('📊 数据流统计: $_dataFrameCount frames/sec, '
              '本次${packet.frameCount}帧, '
              '包大小:${value.length}字节');
          _dataFrameCount = 0;
        }
      }
      _lastDataTime = now;

      // 回调到业务层
      onImuData?.call(packet);

    } catch (e) {
      print('数据流解析错误: $e');
      // 数据流错误不触发onError，避免高频报错
    }
  }

  // ==================== 便捷方法 ====================

  /// 开始录制（带确认）
  Future<bool> startRecording() async {
    final ack = await sendCommand(CmdType.SYS_RECORDING);
    return ack.isSuccess;
  }

  /// 紧急停止（带确认）
  Future<bool> emergencyStop() async {
    final ack = await sendCommand(CmdType.SYS_ESTOP);
    return ack.isSuccess;
  }

  /// 校准指定节点
  Future<bool> calibrateNode(int nodeId) async {
    final ack = await sendCommand(
      CmdType.CALIBRATE_NODE,
      params: [nodeId, 0, 0, 0],
    );
    return ack.isSuccess;
  }
}