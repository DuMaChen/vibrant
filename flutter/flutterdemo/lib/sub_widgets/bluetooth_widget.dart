import 'dart:math';

import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:fl_chart/fl_chart.dart';
import 'package:path_provider/path_provider.dart';
import 'dart:io';
import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';
import '../models/ctrl_signal.dart';
import '../models/imu_data_packet.dart';
import '../services/model_manager.dart';
import '../services/api_service.dart';
import '../services/upload_manager.dart';

// 数据包类型枚举
enum PacketType {
  ackControl, // ACK控制信号包
  sensorData, // 传感器数据包
  nodeHealth, // 节点健康通报包
  unknown, // 未知类型
}

class BluetoothWidget extends StatefulWidget {
  const BluetoothWidget({super.key});

  @override
  State<BluetoothWidget> createState() => _BluetoothWidgetState();
}

class _BluetoothWidgetState extends State<BluetoothWidget> {
  List<BluetoothDevice> deviceList = [];
  List<BluetoothDevice> filteredDeviceList = [];
  BluetoothDevice? connectedDevice;
  BluetoothCharacteristic? controlCharacteristic;   // 只写 - 发控制命令
  BluetoothCharacteristic? statusCharacteristic;    // Notify - 收状态
  BluetoothCharacteristic? dataStreamCharacteristic; // Notify - 收IMU数据
  bool isScanning = false;
  bool isConnected = false;

  final TextEditingController _inputController = TextEditingController();
  final TextEditingController _searchController = TextEditingController();
  String sendData = "显示发送的数据";
  String receiveData = "显示接收的数据";

  // static const String SERVICE_UUID = "你的128位服务UUID";


  // MPU9250数据相关
  List<AngleDataPoint> angleDataPoints = [];
  List<AccelDataPoint> accelDataPoints = []; // 新增
  IMUDataPacket? latestIMUData;
  List<IMUDataPacket> sessionData = [];
  Map<int, List<IMUDataPacket>> sensorDataMap = {}; // 按传感器ID分组存储数据
  Map<int, IMUDataPacket> _latestSensorData = {};
  Timer? _predictionTimer;
  int _requiredSensorCount = 2; // 需要的传感器数量，根据实际情况调整
  DateTime? connectionStartTime;
  String? currentDeviceId;
  StreamSubscription<List<ScanResult>>? _scanSubscription;

  // 图表显示控制
  static const int maxDataPoints = 50; // 最多显示50个数据点
  Timer? _chartUpdateTimer;
  bool showAccelChart = true; // 显示加速度图表  // 新增
  bool showAngleChart = false; // 显示角度图表  // 修改默认值
  bool showGyroChart = false; // 显示陀螺仪图表  // 新增

  // 记录当前等待的ACK信息
  int? _waitingAckSequenceNum;
  int? _waitingAckControlSignal;
  Completer<bool>? _ackCompleter;

  // 控制信号相关
  int _sequenceNumber = 0;
  bool _isRecording = false;
  bool _isDeviceStarted = false;
  bool _isRecordingPaused = false; // 录制暂停状态
  bool _canStartRecording = false; // 是否可以开始录制
  bool _canStopRecording = false; // 是否可以停止录制
  bool _canResumeRecording = false; // 是否可以恢复录制

  // 模型管理器
  ModelManager? _modelManager;

  String? _currentActivityType; // 当前运动类别
  double? _currentActivityProb; // 当前运动类别概率

  @override
  void initState() {
    super.initState();
    // 初始化过滤列表
    filteredDeviceList = deviceList;
    // 监听搜索框变化
    _searchController.addListener(_filterDevices);
    // 设置ESP32默认搜索
    _searchController.text = "ESP32-S3-RF-BLE";
    // 延迟检查权限，避免在构建期间显示对话框
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _checkPermissions();
      _initializeModel(); // 初始化模型管理器
    });
  }

  @override
  void dispose() {
    _inputController.dispose();
    _searchController.dispose();
    _chartUpdateTimer?.cancel();

    _scanSubscription?.cancel();

    // 清理模型管理器
    _modelManager?.dispose();

    // 清理蓝牙连接
    if (connectedDevice != null) {
      connectedDevice!.disconnect().catchError((error) {
        print('断开连接时出错: $error');
      });
    }

    // 清理数据
    sessionData.clear();
    angleDataPoints.clear();
    _predictionTimer?.cancel();

    super.dispose();
  }

  // 过滤设备列表
  void _filterDevices() {
    String searchText = _searchController.text.toLowerCase();
    setState(() {
      if (searchText.isEmpty) {
        filteredDeviceList = List.from(deviceList);
      } else {
        filteredDeviceList = deviceList.where((device) {
          String deviceName = device.platformName.toLowerCase();
          String deviceId = device.remoteId.toString().toLowerCase();
          return deviceName.contains(searchText) ||
              deviceId.contains(searchText);
        }).toList();
      }
    });
  }

  // 清除搜索
  void _clearSearch() {
    _searchController.clear();
  }

  // 初始化模型管理器
  Future<void> _initializeModel() async {
    try {
      _modelManager = ModelManager();
      await _modelManager!.initialize();
      _showToast('模型管理器初始化成功');
    } catch (e) {
      print('模型管理器初始化失败: $e');
      _showToast('模型管理器初始化失败: $e');
    }
  }

  // 检查权限
  Future<bool> _checkPermissions() async {
    try {
      // 检查蓝牙是否开启
      bool isBluetoothOn = await FlutterBluePlus.isOn;
      if (!isBluetoothOn) {
        _showToast("请先开启蓝牙");
        return false;
      }

      // 请求权限
      Map<Permission, PermissionStatus> statuses = await [
        Permission.bluetoothScan,
        Permission.bluetoothConnect,
        Permission.bluetoothAdvertise,
        Permission.location,
      ].request();

      // 检查权限状态
      List<String> deniedPermissions = [];
      statuses.forEach((permission, status) {
        if (status != PermissionStatus.granted) {
          String permissionName = permission.toString().split('.').last;
          deniedPermissions.add(permissionName);
        }
      });

      if (deniedPermissions.isNotEmpty) {
        _showToast("缺少权限: ${deniedPermissions.join(', ')}，请在设置中授权");
        return false;
      }

      return true;
    } catch (e) {
      print('权限检查失败: $e');
      _showToast("权限检查失败: $e");
      return false;
    }
  }

  // 开始/停止搜索设备
  Future<void> _toggleDiscovery() async {
    if (isScanning) {
      // 停止扫描
      try {
        await FlutterBluePlus.stopScan();
        await _scanSubscription?.cancel();
        setState(() {
          isScanning = false;
        });
        _showToast("搜索设备结束!");
      } catch (e) {
        print('停止扫描失败: $e');
        _showToast("停止扫描失败: $e");
      }
    } else {
      // 开始扫描前检查权限
      bool hasPermissions = await _checkPermissions();
      if (!hasPermissions) {
        return;
      }

      try {
        setState(() {
          deviceList.clear();
          filteredDeviceList.clear();
          isScanning = true;
        });
        _showToast("搜索设备开始...");

        // 开始扫描
        await FlutterBluePlus.startScan(timeout: const Duration(seconds: 10));

        // 监听扫描结果
        _scanSubscription = FlutterBluePlus.scanResults.listen(
          (results) {
            for (ScanResult result in results) {
              if (!deviceList.contains(result.device) &&
                  result.device.platformName.isNotEmpty) {
                setState(() {
                  deviceList.add(result.device);
                });
                // 触发过滤更新
                _filterDevices();
              }
            }
          },
          onError: (error) {
            print('扫描结果监听错误: $error');
            _showToast('扫描出错: $error');
            setState(() {
              isScanning = false;
            });
          },
        );

        // 10秒后自动停止扫描
        Future.delayed(const Duration(seconds: 10), () {
          if (mounted && isScanning) {
            setState(() {
              isScanning = false;
            });
            _showToast("搜索设备结束!");
          }
        });
      } catch (e) {
        print('开始扫描失败: $e');
        _showToast("开始扫描失败: $e");
        setState(() {
          isScanning = false;
        });
      }
    }
  }

  // 连接设备
  Future<void> _connectToDevice(BluetoothDevice device) async {
    try {
      _showToast("正在连接到 ${device.platformName}...");

      // 设置连接超时
      await device.connect(timeout: const Duration(seconds: 15));
      final mtu = await device.requestMtu(247);  // 请求247字节的MTU
      connectedDevice = device;

      // 初始化数据会话
      connectionStartTime = DateTime.now();
      currentDeviceId = device.remoteId.toString();
      sessionData.clear();
      angleDataPoints.clear();

      // 发现服务
      List<BluetoothService> services = await device.discoverServices();

      bool foundService = false;


      for (BluetoothService service in services) {
        for (BluetoothCharacteristic characteristic in service.characteristics) {
          final uuidStr = characteristic.uuid.toString().toLowerCase();

          // 匹配控制特征 (Write)
          if (uuidStr == CONTROL_CHAR_UUID.toLowerCase()) {
            if (characteristic.properties.write || characteristic.properties.writeWithoutResponse) {
              controlCharacteristic = characteristic;
              // print('✓ 控制特征已绑定: ${characteristic.uuid}');
              // print('  支持Write: ${characteristic.properties.write}');
              // print('  支持WriteNR: ${characteristic.properties.writeWithoutResponse}');
            }
          }

          // 匹配状态特征 (Notify)
          else if (uuidStr == STATUS_CHAR_UUID.toLowerCase()) {
            if (characteristic.properties.notify) {
              statusCharacteristic = characteristic;
              // print('✓ 状态特征已绑定: ${characteristic.uuid}');

              // 启用通知并监听
              await characteristic.setNotifyValue(true);
              characteristic.lastValueStream.listen(
                    (value) => _onStatusReceived(value),
                onError: (error) => print('状态流错误: $error'),
              );
            }
          }

          // 匹配数据流特征 (Notify)
          else if (uuidStr == DATA_STREAM_CHAR_UUID.toLowerCase()) {
            if (characteristic.properties.notify) {
              dataStreamCharacteristic = characteristic;
              print('✓ 数据流特征已绑定: ${characteristic.uuid}');

              // 启用通知并监听
              await characteristic.setNotifyValue(true);
              characteristic.lastValueStream.listen(
                    (value) => _onDataStreamReceived(value),
                onError: (error) => print('数据流错误: $error'),
              );
            }
          }

          foundService = controlCharacteristic != null
              && statusCharacteristic != null
              && dataStreamCharacteristic !=null;
        }
      }

      // 5. 验证所有必需特征是否找到
      if (!foundService) {
        throw Exception('未找到目标服务');
      }

      if (controlCharacteristic == null) {
        throw Exception('未找到控制特征');
      }
      if (statusCharacteristic == null) {
        throw Exception('未找到状态特征');
      }
      if (dataStreamCharacteristic == null) {
        throw Exception('未找到数据流特征');
      }

      isConnected = true;
      setState(() {
        isConnected = true;
      });
      _showToast("连接成功，MTU: $mtu");

    } catch (e) {
      _showToast("连接失败: $e");
      await disconnect();
    }
  }

  // 发送控制命令到ESP32
  Future<void> sendControlCommand(List<int> command) async {
    if (controlCharacteristic == null || !isConnected) {
      throw Exception('未连接或控制特征未就绪');
    }

    // 根据数据大小和紧急程度选择写入方式
    final useWriteWithResponse = command.length <= 40; // 小数据用有响应

    try {
      await controlCharacteristic!.write(
        command,
        withoutResponse: !useWriteWithResponse,  // 大数据用无响应写入
      );
      print('控制命令已发送: ${command.map((e) => e.toRadixString(16)).join(' ')}');
    } catch (e) {
      print('发送控制命令失败: $e');
      rethrow;
    }
  }

  // 处理状态通知（低频，如电池、连接状态、错误码）
  void _onStatusReceived(List<int> value) {
    if (value.isEmpty) return;

    print('收到状态数据: ${value.length} bytes');
    // 解析状态帧...
    // 例如: [状态码(1) + 载荷(n)]
  }

  // 处理IMU数据流（高频，大包247字节）
  void _onDataStreamReceived(List<int> value) {
    if (value.isEmpty) return;

    // MTU 247 意味着每包最大244字节有效数据（3字节ATT头）
    // 如果IMU数据更大，需要在这里做分包重组
    print('收到IMU数据: ${value.length} bytes');

    // TODO:解析IMU数据帧...
    // 建议帧格式: [帧头(2) + 序列号(1) + 传感器数据(n) + 校验(1)]
  }

  Future<void> disconnect() async {
    // 清理通知订阅
    if (statusCharacteristic != null) {
      await statusCharacteristic!.setNotifyValue(false);
    }
    if (dataStreamCharacteristic != null) {
      await dataStreamCharacteristic!.setNotifyValue(false);
    }

    if (connectedDevice != null) {
      await connectedDevice!.disconnect();
    }

    connectedDevice = null;
    controlCharacteristic = null;
    statusCharacteristic = null;
    dataStreamCharacteristic = null;
    isConnected = false;
  }


  // 断开连接
  Future<void> _disconnectDevice() async {
    if (connectedDevice != null) {
      // 保存会话数据
      await _saveSessionData();

      await connectedDevice!.disconnect();
      setState(() {
        connectedDevice = null;
        isConnected = false;
        controlCharacteristic = null;
        statusCharacteristic = null;
        dataStreamCharacteristic = null;
      });
      _showToast("设备已断开连接，数据已保存");
    }
  }

  // 发送数据
  @Deprecated('废弃注释')
  Future<void> _sendData() async {
    String inputText = _inputController.text;
    if (inputText.isEmpty) {
      inputText = "Hello BLE";
    }

    if (writeCharacteristic == null) {
      _showToast("发送失败，请检查连接");
      return;
    }

    try {
      List<int> data = inputText.codeUnits;
      await writeCharacteristic!.write(data);
      _appendToSendData(inputText);
      _showToast("数据发送成功");
    } catch (e) {
      _showToast("发送失败，请检查连接");
    }
  }

  // 发送控制信号
  Future<void> _sendControlSignal(CtrlSignal signal, String description) async {
    if (writeCharacteristic == null) {
      _showToast("发送失败，请检查连接");
      return;
    }

    try {
      // 1. 准备发送数据
      List<int> data = signal.toBytes();
      final sentSequenceNum = signal.sequenceNum;
      final sentControlSignal = signal.controlSignal;

      // 2. 初始化等待ACK的Completer
      _ackCompleter = Completer<bool>();
      _waitingAckSequenceNum =
          sentSequenceNum; // 期望ACK序列号为发送序列号（匹配main.cpp逻辑）
      _waitingAckControlSignal = sentControlSignal;

      Timer(const Duration(seconds: 1), () {
        // 安全检查：先判断_ackCompleter是否为null，再检查是否完成
        if (_ackCompleter != null && !_ackCompleter!.isCompleted) {
          _ackCompleter!.complete(false);
          _showToast("$description 超时未收到ACK");
          _resetAckWaitingState();
        }
      });

      // 4. 发送控制信号
      await writeCharacteristic!.write(data);
      String hexString = data
          .map((byte) => byte.toRadixString(16).padLeft(2, '0').toUpperCase())
          .join(' ');
      _appendToSendData('$description: $hexString');
      print('发送控制信号: $signal，等待ACK...');

      // 5. 等待ACK验证结果
      final ackValid = await _ackCompleter!.future;
      if (ackValid) {
        _showToast("$description 发送成功（已收到有效ACK）");
        print('$description 收到有效ACK');
      } else {
        _showToast("$description 未收到有效ACK");
      }
    } catch (e) {
      _showToast("发送失败: $e");
      print('发送控制信号失败: $e');
      _resetAckWaitingState();
    }
  }

  // 重置ACK等待状态
  void _resetAckWaitingState() {
    _waitingAckSequenceNum = null;
    _waitingAckControlSignal = null;
    _ackCompleter = null;
  }

  // 启动设备 - 发送指令码：0x40 (CTRL_SIGNAL_RESET)
  Future<void> _startDevice() async {
    CtrlSignal signal = CtrlSignal.createStartDeviceSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "启动设备");
    setState(() {
      _isDeviceStarted = true;
      _canStartRecording = true; // 启动设备后，开始录制按钮启用
      _canStopRecording = false; // 停止录制按钮禁用
      _canResumeRecording = false; // 恢复录制按钮禁用
    });
  }

  // 停止设备 - 发送指令码：0x80 (CTRL_SIGNAL_EMERGENCY_STOP)
  Future<void> _stopDevice() async {
    CtrlSignal signal = CtrlSignal.createStopDeviceSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "停止设备");
    setState(() {
      _isDeviceStarted = false;
      _isRecording = false;
      _isRecordingPaused = false;
      _canStartRecording = false;
      _canStopRecording = false;
      _canResumeRecording = false;
    });
  }

  // 开始录制 - 发送指令码：0x04 (CTRL_SIGNAL_START)
  Future<void> _startRecording() async {
    // 清空之前的录制数据
    sessionData.clear();

    CtrlSignal signal = CtrlSignal.createStartRecordingSignal(
      ++_sequenceNumber,
    );
    await _sendControlSignal(signal, "开始录制");
    setState(() {
      _isRecording = true;
      _isRecordingPaused = false;
      _canStartRecording = false; // 开始录制后，该按钮禁用
      _canStopRecording = true; // 停止录制按钮启用
      _canResumeRecording = false; // 恢复录制按钮禁用
    });
  }

  // 停止录制 - 发送指令码：0x20 (CTRL_SIGNAL_STOP)
  Future<void> _stopRecording() async {
    CtrlSignal signal = CtrlSignal.createStopRecordingSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "停止录制");

    // 保存录制的数据
    await _saveRecordingData();

    setState(() {
      _isRecording = false;
      _isRecordingPaused = false;
      _canStartRecording = true; // 停止录制后，开始录制按钮启用
      _canStopRecording = false; // 停止录制按钮禁用
      _canResumeRecording = false; // 恢复录制按钮禁用
    });
  }

  // 暂停录制 - 发送指令码：0x10 (CTRL_SIGNAL_PAUSE)
  Future<void> _pauseRecording() async {
    CtrlSignal signal = CtrlSignal.createPauseRecordingSignal(
      ++_sequenceNumber,
    );
    await _sendControlSignal(signal, "暂停录制");
    setState(() {
      _isRecording = false;
      _isRecordingPaused = true;
      _canStartRecording = false; // 暂停后，开始录制按钮禁用
      _canStopRecording = true; // 停止录制按钮保持启用
      _canResumeRecording = true; // 恢复录制按钮启用
    });
  }

  // 恢复录制 - 发送指令码：0x08 (CTRL_SIGNAL_RESUME)
  Future<void> _resumeRecording() async {
    CtrlSignal signal = CtrlSignal.createResumeRecordingSignal(
      ++_sequenceNumber,
    );
    await _sendControlSignal(signal, "恢复录制");
    setState(() {
      _isRecording = true;
      _isRecordingPaused = false;
      _canStartRecording = false; // 恢复录制后，开始录制按钮禁用
      _canStopRecording = true; // 停止录制按钮保持启用
      _canResumeRecording = false; // 恢复录制按钮禁用
    });
  }

  // 接收数据处理
  void _onDataReceived(List<int> data) {
    try {
      if (!mounted) return;

      String hexString = data
          .map((byte) => byte.toRadixString(16).padLeft(2, '0').toUpperCase())
          .join(' ');
      _appendToReceiveData(hexString);

      // 识别数据包类型
      PacketType packetType = _identifyPacketType(data);

      switch (packetType) {
        case PacketType.ackControl:
          _handleAckControlPacket(data);
          break;

        case PacketType.sensorData:
          // 仅在录制状态时处理传感器数据包
          if (_isRecording) {
            _handleSensorDataPacket(data);
          } else {
            _showToast("收到传感器数据包，但未在录制状态 (${data.length}字节)");
          }
          break;

        case PacketType.unknown:
        default:
          _showToast("收到未知数据包 $hexString (${data.length}字节)");
          break;
      }
    } catch (e) {
      print('数据接收处理错误: $e');
      _showToast("数据处理出错: $e");
    }
  }

  // 处理ACK控制信号包
  void _handleAckControlPacket(List<int> data) {
    // 1. 转换数据类型并尝试解析出控制信号（包含ACK信息）
    final uint8Data = Uint8List.fromList(data); // 转换为Uint8List
    final ackSignal = CtrlSignal.fromBytes(uint8Data);
    if (ackSignal == null) {
      _showToast("收到无效格式的ACK包");
      return;
    }

    // 2. 检查是否是当前等待的ACK
    if (_waitingAckSequenceNum == null ||
        _waitingAckControlSignal == null ||
        _ackCompleter == null) {
      _showToast("收到未预期的ACK包: ${ackSignal.toString()}");
      return;
    }

    // 3. 验证ACK关键信息（匹配main.cpp中analyze_ble_ctrl的ACK逻辑）
    final isAckValid =
        ackSignal.sequenceNum == _waitingAckSequenceNum && // 序列号匹配（发送序列号+1）
            (ackSignal.commFlag & CtrlSignalConstants.commFlagAck) !=
                0 && // 包含ACK标志
            ackSignal.controlSignal == _waitingAckControlSignal; // 控制信号类型匹配

    // 4. 处理验证结果
    if (isAckValid) {
      _showToast("收到有效ACK: ${ackSignal.toString()}");
      _ackCompleter!.complete(true);
    } else {
      _showToast(
        "收到不匹配的ACK: 期望[seq: $_waitingAckSequenceNum, signal: 0x${_waitingAckControlSignal!.toRadixString(16)}], 实际[seq: ${ackSignal.sequenceNum}, signal: 0x${ackSignal.controlSignal.toRadixString(16)}]",
      );
      // 不完成Completer，等待超时或正确ACK
    }

    // 5. 验证通过后重置等待状态
    if (isAckValid) {
      _resetAckWaitingState();
    }
  }

  // 处理传感器数据包
  void _handleSensorDataPacket(List<int> data) {
    if (data.length == 32) {
      IMUDataPacket? mpu9250Data = IMUDataPacket.fromBytes(data);
      if (mpu9250Data != null) {
        _processMPU9250DataBySensor(mpu9250Data);
        // 减少Toast频率，避免UI卡顿，只在录制状态下显示录制数据计数
        if (sessionData.length % 100 == 0) {
          _showToast("已录制${sessionData.length}条运动数据");
        }
      } else {
        _showToast("传感器数据解析失败");
      }
    } else {
      String hexString = data
          .map((byte) => byte.toRadixString(16).padLeft(2, '0').toUpperCase())
          .join(' ');
      _showToast("传感器数据包长度异常: $hexString (${data.length}字节)");
    }
  }

  // 添加发送数据到显示区域
  void _appendToSendData(String data) {
    setState(() {
      if (sendData == "显示发送的数据") {
        sendData = data;
      } else {
        sendData += "\n$data";
      }
    });
  }

  // 添加接收数据到显示区域
  void _appendToReceiveData(String data) {
    setState(() {
      if (receiveData == "显示接收的数据") {
        receiveData = data;
      } else {
        receiveData += "\n$data";
      }
    });
  }

  // 清除日志
  void _clearLog() {
    setState(() {
      sendData = "显示发送的数据";
      receiveData = "显示接收的数据";
    });
  }

  // 按传感器ID处理MPU9250数据
  void _processMPU9250DataBySensor(IMUDataPacket data) {
    try {
      // 数据有效性检查
      if (!_isValidAngleData(data)) {
        print('无效的传感器数据: $data');
        return;
      }

      setState(() {
        latestIMUData = data;
        // 录制状态下保存数据
        if (_isRecording) {
          if (sessionData.length > 10000) {
            sessionData = sessionData.sublist(sessionData.length - 8000);
            print('会话数据过多，已清理旧数据');
          }
          sessionData.add(data);
          // 按传感器ID分组存储
          int sensorId = data.sensorId;
          if (!sensorDataMap.containsKey(sensorId)) {
            sensorDataMap[sensorId] = [];
          }
          sensorDataMap[sensorId]!.add(data);
          if (sensorDataMap[sensorId]!.length > 5000) {
            sensorDataMap[sensorId] = sensorDataMap[sensorId]!.sublist(sensorDataMap[sensorId]!.length - 4000);
          }
        }

        // 缓存最新的传感器数据
        _latestSensorData[data.sensorId] = data;

        // 取消之前的定时器，避免重复预测
        _predictionTimer?.cancel();

        // 启动新的定时器，等待其他传感器数据
        _predictionTimer = Timer(const Duration(milliseconds: 50), () {
          // 检查是否收集到了所有必要传感器的数据
          if (_latestSensorData.length >= _requiredSensorCount) {
            _performPredictionWithAllSensors().catchError((error) {
              print('预测过程中发生错误: $error');
            });
          }
        });

        // 图表数据处理
        angleDataPoints.add(AngleDataPoint.fromMPU9250Data(data));
        accelDataPoints.add(AccelDataPoint.fromMPU9250Data(data));
        if (angleDataPoints.length > maxDataPoints) {
          angleDataPoints.removeRange(0, angleDataPoints.length - maxDataPoints);
        }
        if (accelDataPoints.length > maxDataPoints) {
          accelDataPoints.removeRange(0, accelDataPoints.length - maxDataPoints);
        }
      });

      _throttleChartUpdate();
    } catch (e) {
      print('处理传感器数据出错: $e');
    }
  }

  Future<void> _performPredictionWithAllSensors() async {
    if (_latestSensorData.isEmpty || _latestSensorData.length != 2) {
      // 确保只有2个传感器且数据同步（由下位机保证）
      return;
    }

    Map<String, dynamic>? finalPrediction;
    // 按传感器ID排序，确保推理顺序固定（下位机保证同序号同步）
    List<int> sortedSensorIds = _latestSensorData.keys.toList()..sort();

    for (int sensorId in sortedSensorIds) {
      IMUDataPacket data = _latestSensorData[sensorId]!;
      // 提取单个传感器的6特征（陀螺仪3轴+加速度3轴）
      List<double> singleSensorFeatures = _extract6AxisFeatures(data);

      // 逐个传感器送入模型推理
      Map<String, dynamic>? predictionResult = await _predictWithModel(singleSensorFeatures);
      if (predictionResult != null) {
        // 保存当前推理结果，最后一个传感器的结果会覆盖前面的
        finalPrediction = predictionResult;
        print('传感器$sensorId 推理结果：${predictionResult['predicted_class']}（概率：${(predictionResult['max_probability'] * 100).toStringAsFixed(1)}%）');
      }
    }

    // 仅使用最后一个传感器的推理结果更新UI
    if (finalPrediction != null) {
      final className = finalPrediction['predicted_class'];
      final probability = finalPrediction['max_probability'];
      _updatePredictionUI(className, probability);
    }
  }

  // 数据有效性检查
  bool _isValidAngleData(IMUDataPacket data) {
    // 检查角度值是否在合理范围内
    if (data.anglePitch.abs() > 180 ||
        data.angleRoll.abs() > 180 ||
        data.angleYaw.abs() > 180) {
      return false;
    }

    // 检查是否为NaN或无穷大
    if (data.anglePitch.isNaN ||
        data.angleRoll.isNaN ||
        data.angleYaw.isNaN ||
        data.anglePitch.isInfinite ||
        data.angleRoll.isInfinite ||
        data.angleYaw.isInfinite) {
      return false;
    }

    return true;
  }

  void _updatePredictionUI(String className, double probability) {
    // 仅当概率>0.5或类别变化时更新UI（避免频繁刷新）
    if ((_currentActivityType != className) || (probability > 0.5 && ( _currentActivityProb == null || (probability - _currentActivityProb!).abs() > 0.1))) {
      setState(() {
        _currentActivityType = className;
        _currentActivityProb = probability;
      });
    }
  }



  // 识别数据包类型
  PacketType _identifyPacketType(List<int> data) {
    if (data.length < 4) {
      return PacketType.unknown;
    }

    // 检查ACK控制信号包
    if (_isAckControlPacket(data)) {
      return PacketType.ackControl;
    }

    // 检查传感器数据包
    if (_isSensorDataPacket(data)) {
      return PacketType.sensorData;
    }

    return PacketType.unknown;
  }

  // 检查是否为ACK控制信号包
  bool _isAckControlPacket(List<int> data) {
    // 检查version_type字段（第3-4字节）是否为0x0100
    if (data.length >= 4) {
      int versionType = (data[3] << 8) | data[2]; // 小端序
      if (versionType != 0x0100) {
        return false;
      }
    }

    // 校验和验证（如果数据包足够长）
    if (data.length >= 8) {
      return _verifyChecksum(data);
    }

    return true;
  }

  // 检查是否为传感器数据包
  bool _isSensorDataPacket(List<int> data) {
    if (data.length != 32) {
      return false;
    }
    // 获取data_flag字段 (根据C结构体定义，位于第3个字节，索引为2)
    // 结构体定义：pkt_seq(2字节) -> data_flag(1字节) -> sensor_id(1字节)
    int dataFlag = data[2];

    // 检查高4位是否为全1 (0xF0)
    int highNibble = dataFlag & CtrlSignalConstants.highNibbleMask;
    if (highNibble != CtrlSignalConstants.highNibbleMask) {
      return false;
    }

    // 检查传感器ID是否有效 (1-15)
    int sensorId = data[3]; // 根据结构体定义，sensor_id位于第4个字节，索引为3
    if (sensorId < 0x01 || sensorId > 0xFD) {
      return false;
    }

    return true;
  }

  // 校验和验证
  bool _verifyChecksum(List<int> data) {
    // 1. 校验数据长度是否匹配结构体大小
    const int totalLen = 32;
    const int checksumOffset =
        14; // 替换为实际的offsetof(CtrlSignalTypedef, checksum)
    if (data.length != totalLen) {
      return false;
    }

    // 2. 计算除checksum自身外所有字节的和
    int sum = 0;
    for (int i = 0; i < totalLen; i++) {
      if (i == checksumOffset) {
        continue; // 跳过校验和自身的字节
      }
      sum += data[i];
    }

    // 3. 取低8位作为计算出的校验和
    int calculatedChecksum = sum & 0xFF;

    // 4. 获取数据中存储的校验和（checksum成员对应的字节）
    int packetChecksum = data[checksumOffset];

    // 5. 对比校验
    return calculatedChecksum == packetChecksum;
  }

  // 节流图表更新，避免过于频繁的重绘
  void _throttleChartUpdate() {
    _chartUpdateTimer?.cancel();
    _chartUpdateTimer = Timer(const Duration(milliseconds: 100), () {
      if (mounted) {
        setState(() {
          // 触发图表重绘
        });
      }
    });
  }

  List<double> _extract6AxisFeatures(IMUDataPacket data) {
    // 特征顺序严格匹配scaler_info.json：gyroX_dps → gyroY_dps → gyroZ_dps → accelX_mg → accelY_mg → accelZ_mg
    return [
      data.gyroDps[0].toDouble(),  // 陀螺仪X轴（°/s）
      data.gyroDps[1].toDouble(),  // 陀螺仪Y轴（°/s）
      data.gyroDps[2].toDouble(),  // 陀螺仪Z轴（°/s）
      data.accelMg[0].toDouble(),  // 加速度X轴（mg）
      data.accelMg[1].toDouble(),  // 加速度Y轴（mg）
      data.accelMg[2].toDouble()   // 加速度Z轴（mg）
    ];
  }

  // 计算三维向量模长（辅助函数）
  double _calculateMagnitude(List<int> vector) {
    return sqrt(
      vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2],
    ).toDouble();
  }

  // 保持原有预测调用方法，确保输入为特征
  Future<Map<String, dynamic>?> _predictWithModel(List<double> inputData) async {
    if (_modelManager == null || !_modelManager!.isModelLoaded) {
      _showToast('模型未加载，无法预测');
      return null;
    }
    // 调用修改后的predict方法，返回结构化结果
    return await _modelManager!.predict(inputData);
  }

  // 保存录制数据（支持多种格式）并自动上传
  Future<void> _saveRecordingData() async {
    if (sensorDataMap.isEmpty) {
      _showToast('没有录制数据需要保存');
      return;
    }

    try {
      // 创建基础文件名
      String timestamp = DateTime.now().millisecondsSinceEpoch.toString();
      String deviceIdClean =
          currentDeviceId?.replaceAll(':', '').replaceAll('-', '') ?? 'unknown';
      String baseFileName =
          '${timestamp}_${deviceIdClean}_multisensor_recording';

      // 获取应用文档目录
      Directory appDocDir;
      try {
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        appDocDir = await getApplicationSupportDirectory();
      }

      // 创建多传感器数据子目录
      Directory dataDir = Directory('${appDocDir.path}/multisensor_recordings');
      if (!await dataDir.exists()) {
        await dataDir.create(recursive: true);
      }

      // 计算总数据量
      int totalDataPoints = 0;
      sensorDataMap.forEach((sensorId, dataList) {
        totalDataPoints += dataList.length;
      });

      // 保存CSV格式
      await _saveAsCSV(dataDir, baseFileName, totalDataPoints);

      // 保存JSON格式
      await _saveAsJSON(dataDir, baseFileName, totalDataPoints);

      // 保存纯文本格式
      await _saveAsText(dataDir, baseFileName, totalDataPoints);

      // 显示保存成功的提示
      if (mounted) {
        _showToast('多传感器数据已保存: $totalDataPoints条记录 (CSV/JSON/TXT)');
      }

      // 自动上传CSV文件到后端
      String csvFilePath = '${dataDir.path}/$baseFileName.csv';
      await _uploadRecordedData(csvFilePath, totalDataPoints);
    } catch (e) {
      print('保存录制数据失败: $e');
      if (mounted) {
        _showToast('录制数据保存失败: $e');
      }
    }
  }

  // 上传录制数据到后端
  Future<void> _uploadRecordedData(String filePath, int totalDataPoints) async {
    try {
      // 检查用户是否已登录
      final token = await ApiService.getToken();
      if (token == null) {
        print('用户未登录，跳过自动上传');
        if (mounted) {
          _showToast('数据已保存本地，登录后可上传到云端');
        }
        return;
      }

      // 显示上传中提示
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(
            content: Row(
              children: [
                SizedBox(
                  width: 16,
                  height: 16,
                  child: CircularProgressIndicator(
                    strokeWidth: 2,
                    color: Colors.white,
                  ),
                ),
                SizedBox(width: 12),
                Text('正在上传数据到服务器...'),
              ],
            ),
            duration: Duration(seconds: 30), // 上传完后手动 hide
          ),
        );
      }

      // 调用并发分片上传
      UploadManager().startUpload(
        filePath,
        fields: {
          'description': '蓝牙录制数据 - $totalDataPoints 条记录',
        },
        onProgress: (progress) {
          // 这里可以更新进度条，如果需要的话
        },
        onComplete: (result) {
          if (mounted) {
            ScaffoldMessenger.of(context).hideCurrentSnackBar();
            _showToast('数据已上传到服务器');
            print('数据上传成功: $result');
          }
        },
        onError: (error) {
          print('上传数据失败: $error');
          if (mounted) {
            ScaffoldMessenger.of(context).hideCurrentSnackBar();
            _showToast('上传失败，数据已保存在本地');
          }
        },
      );
    } catch (e) {
      print('上传数据准备失败: $e');
      if (mounted) {
        ScaffoldMessenger.of(context).hideCurrentSnackBar();
        _showToast('上传失败，数据已保存在本地');
      }
    }
  }

  // 保存为CSV格式
  Future<void> _saveAsCSV(
    Directory dataDir,
    String baseFileName,
    int totalDataPoints,
  ) async {
    File csvFile = File('${dataDir.path}/$baseFileName.csv');
    StringBuffer csvContent = StringBuffer();

    // CSV文件头信息
    csvContent.writeln('# 多传感器MPU9250录制数据文件 (CSV格式)');
    csvContent.writeln('# 录制时间: ${DateTime.now().toIso8601String()}');
    csvContent.writeln('# 设备ID: $currentDeviceId');
    csvContent.writeln('# 传感器数量: ${sensorDataMap.length}');
    csvContent.writeln('# 总数据点数量: $totalDataPoints');
    csvContent.writeln(
      '# 数据格式: 传感器ID,包序号,数据标志,传感器ID,陀螺仪X,陀螺仪Y,陀螺仪Z,加速度X,加速度Y,加速度Z,俯仰角,横滚角,偏航角,时间戳,接收时间',
    );
    csvContent.writeln('SensorID,${IMUDataPacket.csvHeader()}');

    // 按传感器ID排序并写入数据
    List<int> sortedSensorIds = sensorDataMap.keys.toList()..sort();
    for (int sensorId in sortedSensorIds) {
      List<IMUDataPacket> dataList = sensorDataMap[sensorId]!;
      for (IMUDataPacket data in dataList) {
        csvContent.writeln('$sensorId,${data.toCsvString()}');
      }
    }

    await csvFile.writeAsString(csvContent.toString());
    print('CSV数据已保存到: ${csvFile.path}');
  }

  // 保存为JSON格式
  Future<void> _saveAsJSON(
    Directory dataDir,
    String baseFileName,
    int totalDataPoints,
  ) async {
    File jsonFile = File('${dataDir.path}/$baseFileName.json');

    Map<String, dynamic> jsonData = {
      'metadata': {
        'recordingTime': DateTime.now().toIso8601String(),
        'deviceId': currentDeviceId,
        'sensorCount': sensorDataMap.length,
        'totalDataPoints': totalDataPoints,
        'format': 'JSON',
        'description': '多传感器MPU9250录制数据文件',
      },
      'sensors': {},
    };

    // 按传感器ID组织数据
    sensorDataMap.forEach((sensorId, dataList) {
      List<Map<String, dynamic>> sensorDataJson = [];
      for (IMUDataPacket data in dataList) {
        sensorDataJson.add({
          'timestamp': data.receivedTime.toIso8601String(),
          'accelerometer': {
            'x': data.accelRaw[0],
            'y': data.accelRaw[1],
            'z': data.accelRaw[2],
          },
          'gyroscope': {
            'x': data.gyroRaw[0],
            'y': data.gyroRaw[1],
            'z': data.gyroRaw[2],
          },
          'angles': {
            'pitch': data.anglePitch,
            'roll': data.angleRoll,
            'yaw': data.angleYaw,
          },
        });
      }

      jsonData['sensors']['sensor_${sensorId.toString().padLeft(2, '0')}'] = {
        'sensorId': sensorId,
        'dataCount': dataList.length,
        'data': sensorDataJson,
      };
    });

    String jsonString = const JsonEncoder.withIndent('  ').convert(jsonData);
    await jsonFile.writeAsString(jsonString);
    print('JSON数据已保存到: ${jsonFile.path}');
  }

  // 保存为纯文本格式
  Future<void> _saveAsText(
    Directory dataDir,
    String baseFileName,
    int totalDataPoints,
  ) async {
    File txtFile = File('${dataDir.path}/$baseFileName.txt');
    StringBuffer txtContent = StringBuffer();

    // 文本文件头信息
    txtContent.writeln('=== 多传感器MPU9250录制数据文件 (纯文本格式) ===');
    txtContent.writeln('录制时间: ${DateTime.now().toIso8601String()}');
    txtContent.writeln('设备ID: $currentDeviceId');
    txtContent.writeln('传感器数量: ${sensorDataMap.length}');
    txtContent.writeln('总数据点数量: $totalDataPoints');
    txtContent.writeln('');

    // 按传感器ID排序并写入数据
    List<int> sortedSensorIds = sensorDataMap.keys.toList()..sort();
    for (int sensorId in sortedSensorIds) {
      List<IMUDataPacket> dataList = sensorDataMap[sensorId]!;
      txtContent.writeln(
        '--- 传感器 ${sensorId.toString().padLeft(2, '0')} (${dataList.length}条数据) ---',
      );

      for (int i = 0; i < dataList.length; i++) {
        IMUDataPacket data = dataList[i];
        txtContent.writeln('数据点 ${(i + 1).toString().padLeft(4, '0')}:');
        txtContent.writeln('  时间戳: ${data.receivedTime.toIso8601String()}');
        txtContent.writeln(
          '  加速度计: X=${data.accelRaw[0]}, Y=${data.accelRaw[1]}, Z=${data.accelRaw[2]}',
        );
        txtContent.writeln(
          '  陀螺仪:   X=${data.gyroRaw[0]}, Y=${data.gyroRaw[1]}, Z=${data.gyroRaw[2]}',
        );
        txtContent.writeln(
          '  姿态角:   俯仰=${data.anglePitch.toStringAsFixed(1)}°, 横滚=${data.angleRoll.toStringAsFixed(1)}°, 偏航=${data.angleYaw.toStringAsFixed(1)}°',
        );
        txtContent.writeln('');
      }
      txtContent.writeln('');
    }

    await txtFile.writeAsString(txtContent.toString());
    print('TXT数据已保存到: ${txtFile.path}');
  }

  // 保存会话数据
  Future<void> _saveSessionData() async {
    if (sessionData.isEmpty ||
        connectionStartTime == null ||
        currentDeviceId == null) {
      return;
    }

    try {
      // 创建文件名：连接时间戳_设备ID.dat
      String timestamp = connectionStartTime!.millisecondsSinceEpoch.toString();
      String deviceIdClean = currentDeviceId!
          .replaceAll(':', '')
          .replaceAll('-', '');
      String fileName = '${timestamp}_$deviceIdClean.dat';

      // 获取应用文档目录
      Directory appDocDir;
      try {
        // 尝试获取外部存储目录（下载文件夹）
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        // 如果失败，使用应用私有目录
        appDocDir = await getApplicationSupportDirectory();
      }

      // 创建MPU9250数据子目录
      Directory dataDir = Directory('${appDocDir.path}/mpu9250_data');
      if (!await dataDir.exists()) {
        await dataDir.create(recursive: true);
      }

      File file = File('${dataDir.path}/$fileName');

      // 写入CSV格式数据
      StringBuffer csvContent = StringBuffer();
      csvContent.writeln('# MPU9250传感器数据文件');
      csvContent.writeln('# 连接时间: ${connectionStartTime!.toIso8601String()}');
      csvContent.writeln('# 设备ID: $currentDeviceId');
      csvContent.writeln('# 数据点数量: ${sessionData.length}');
      csvContent.writeln('# 数据格式: CSV');
      csvContent.writeln(IMUDataPacket.csvHeader());

      for (IMUDataPacket data in sessionData) {
        csvContent.writeln(data.toCsvString());
      }

      await file.writeAsString(csvContent.toString());
      print('数据已保存到: ${file.path}');

      // 显示保存成功的提示
      if (mounted) {
        _showToast('数据已保存: ${sessionData.length}条记录');
      }
    } catch (e) {
      print('保存数据失败: $e');
      if (mounted) {
        _showToast('数据保存失败: $e');
      }
    }
  }

  // 添加图表切换按钮
  Widget _buildChartToggleButtons() {
    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          ChoiceChip(
            label: const Text('加速度'),
            selected: showAccelChart,
            onSelected: (selected) {
              setState(() {
                showAccelChart = selected;
                showAngleChart = false;
                showGyroChart = false;
              });
            },
          ),
          const SizedBox(width: 8),
          ChoiceChip(
            label: const Text('角度'),
            selected: showAngleChart,
            onSelected: (selected) {
              setState(() {
                showAngleChart = selected;
                showAccelChart = false;
                showGyroChart = false;
              });
            },
          ),
          const SizedBox(width: 8),
          ChoiceChip(
            label: const Text('陀螺仪'),
            selected: showGyroChart,
            onSelected: (selected) {
              setState(() {
                showGyroChart = selected;
                showAccelChart = false;
                showAngleChart = false;
              });
            },
          ),
        ],
      ),
    );
  }

  // 构建加速度图表
  Widget _buildAccelChart(int sensorId, List<IMUDataPacket> dataList) {
    // 准备图表数据，只显示最近的数据点
    List<IMUDataPacket> recentData = dataList.length > maxDataPoints
        ? dataList.sublist(dataList.length - maxDataPoints)
        : dataList;

    List<FlSpot> xSpots = [];
    List<FlSpot> ySpots = [];
    List<FlSpot> zSpots = [];

    for (int i = 0; i < recentData.length; i++) {
      double x = i.toDouble();
      xSpots.add(FlSpot(x, recentData[i].accelMg[0]));
      ySpots.add(FlSpot(x, recentData[i].accelMg[1]));
      zSpots.add(FlSpot(x, recentData[i].accelMg[2]));
    }

    // 获取传感器颜色
    Color sensorColor = _getSensorColor(sensorId);

    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16),
      padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(
        border: Border.all(color: sensorColor.withOpacity(0.3)),
        borderRadius: BorderRadius.circular(8),
        color: sensorColor.withOpacity(0.05),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          // 传感器标题
          Row(
            children: [
              Container(
                width: 12,
                height: 12,
                decoration: BoxDecoration(
                  color: sensorColor,
                  shape: BoxShape.circle,
                ),
              ),
              const SizedBox(width: 8),
              Text(
                '传感器 ${sensorId.toString().padLeft(2, '0')} - 加速度 (${dataList.length}条数据)',
                style: TextStyle(
                  fontSize: 14,
                  fontWeight: FontWeight.bold,
                  color: sensorColor,
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          // 图表
          SizedBox(
            height: 180,
            child: LineChart(
              LineChartData(
                gridData: FlGridData(
                  show: true,
                  drawVerticalLine: true,
                  horizontalInterval: 300, // mg单位
                  verticalInterval: 10,
                  getDrawingHorizontalLine: (value) {
                    return FlLine(
                      color: Colors.grey.withOpacity(0.3),
                      strokeWidth: 1,
                    );
                  },
                  getDrawingVerticalLine: (value) {
                    return FlLine(
                      color: Colors.grey.withOpacity(0.3),
                      strokeWidth: 1,
                    );
                  },
                ),
                titlesData: FlTitlesData(
                  show: true,
                  rightTitles: AxisTitles(
                    sideTitles: SideTitles(showTitles: false),
                  ),
                  topTitles: AxisTitles(
                    sideTitles: SideTitles(showTitles: false),
                  ),
                  bottomTitles: AxisTitles(
                    sideTitles: SideTitles(
                      showTitles: true,
                      reservedSize: 30,
                      interval: 10,
                      getTitlesWidget: (double value, TitleMeta meta) {
                        return SideTitleWidget(
                          axisSide: meta.axisSide,
                          child: Text(
                            value.toInt().toString(),
                            style: const TextStyle(fontSize: 10),
                          ),
                        );
                      },
                    ),
                  ),
                  leftTitles: AxisTitles(
                    sideTitles: SideTitles(
                      showTitles: true,
                      interval: 100,
                      reservedSize: 45,
                      getTitlesWidget: (double value, TitleMeta meta) {
                        return SideTitleWidget(
                          axisSide: meta.axisSide,
                          child: Text(
                            '${value.toInt()}mg',
                            style: const TextStyle(fontSize: 9),
                          ),
                        );
                      },
                    ),
                  ),
                ),
                borderData: FlBorderData(
                  show: true,
                  border: Border.all(color: Colors.grey.withOpacity(0.3)),
                ),
                minX: 0,
                maxX: (recentData.length - 1).toDouble(),
                minY: -300, // -300mg
                maxY: 300, // +300mg
                lineBarsData: [
                  // X轴加速度
                  LineChartBarData(
                    spots: xSpots,
                    isCurved: true,
                    color: Colors.red,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                  // Y轴加速度
                  LineChartBarData(
                    spots: ySpots,
                    isCurved: true,
                    color: Colors.green,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                  // Z轴加速度
                  LineChartBarData(
                    spots: zSpots,
                    isCurved: true,
                    color: Colors.blue,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          // 传感器图例
          _buildAccelLegend(
            sensorId,
            dataList.isNotEmpty ? dataList.last : null,
          ),
        ],
      ),
    );
  }

  // 构建陀螺仪图例
  Widget _buildGyroLegend(int sensorId, IMUDataPacket? latestData) {
    if (latestData == null) {
      return const SizedBox.shrink();
    }

    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceAround,
      children: [
        _buildLegendItem(
          'X轴',
          '${latestData.gyroDps[0].toStringAsFixed(1)}°/s',
          Colors.red,
        ),
        _buildLegendItem(
          'Y轴',
          '${latestData.gyroDps[1].toStringAsFixed(1)}°/s',
          Colors.green,
        ),
        _buildLegendItem(
          'Z轴',
          '${latestData.gyroDps[2].toStringAsFixed(1)}°/s',
          Colors.blue,
        ),
      ],
    );
  }

  // 构建陀螺仪图表
  Widget _buildGyroChart(int sensorId, List<IMUDataPacket> dataList) {
    // 准备图表数据，只显示最近的数据点
    List<IMUDataPacket> recentData = dataList.length > maxDataPoints
        ? dataList.sublist(dataList.length - maxDataPoints)
        : dataList;

    List<FlSpot> xSpots = [];
    List<FlSpot> ySpots = [];
    List<FlSpot> zSpots = [];

    for (int i = 0; i < recentData.length; i++) {
      double x = i.toDouble();
      xSpots.add(FlSpot(x, recentData[i].gyroDps[0]));
      ySpots.add(FlSpot(x, recentData[i].gyroDps[1]));
      zSpots.add(FlSpot(x, recentData[i].gyroDps[2]));
    }

    // 获取传感器颜色
    Color sensorColor = _getSensorColor(sensorId);

    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16),
      padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(
        border: Border.all(color: sensorColor.withOpacity(0.3)),
        borderRadius: BorderRadius.circular(8),
        color: sensorColor.withOpacity(0.05),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          // 传感器标题
          Row(
            children: [
              Container(
                width: 12,
                height: 12,
                decoration: BoxDecoration(
                  color: sensorColor,
                  shape: BoxShape.circle,
                ),
              ),
              const SizedBox(width: 8),
              Text(
                '传感器 ${sensorId.toString().padLeft(2, '0')} - 陀螺仪 (${dataList.length}条数据)',
                style: TextStyle(
                  fontSize: 14,
                  fontWeight: FontWeight.bold,
                  color: sensorColor,
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          // 图表
          SizedBox(
            height: 180,
            child: LineChart(
              LineChartData(
                gridData: FlGridData(
                  show: true,
                  drawVerticalLine: true,
                  horizontalInterval: 300,
                  verticalInterval: 10,
                  getDrawingHorizontalLine: (value) {
                    return FlLine(
                      color: Colors.grey.withOpacity(0.3),
                      strokeWidth: 1,
                    );
                  },
                  getDrawingVerticalLine: (value) {
                    return FlLine(
                      color: Colors.grey.withOpacity(0.3),
                      strokeWidth: 1,
                    );
                  },
                ),
                titlesData: FlTitlesData(
                  show: true,
                  rightTitles: AxisTitles(
                    sideTitles: SideTitles(showTitles: false),
                  ),
                  topTitles: AxisTitles(
                    sideTitles: SideTitles(showTitles: false),
                  ),
                  bottomTitles: AxisTitles(
                    sideTitles: SideTitles(
                      showTitles: true,
                      reservedSize: 30,
                      interval: 20,
                      getTitlesWidget: (value, meta) {
                        return SideTitleWidget(
                          axisSide: meta.axisSide,
                          child: Text(
                            value.toInt().toString(),
                            style: const TextStyle(
                              color: Colors.grey,
                              fontWeight: FontWeight.bold,
                              fontSize: 10,
                            ),
                          ),
                        );
                      },
                    ),
                  ),
                  leftTitles: AxisTitles(
                    sideTitles: SideTitles(
                      showTitles: true,
                      interval: 300,
                      reservedSize: 42,
                      getTitlesWidget: (value, meta) {
                        return SideTitleWidget(
                          axisSide: meta.axisSide,
                          child: Text(
                            '${value.toInt()}°/s',
                            style: const TextStyle(
                              color: Colors.grey,
                              fontWeight: FontWeight.bold,
                              fontSize: 10,
                            ),
                          ),
                        );
                      },
                    ),
                  ),
                ),
                borderData: FlBorderData(
                  show: true,
                  border: Border.all(color: Colors.grey.withOpacity(0.3)),
                ),
                minX: 0,
                maxX: (recentData.length - 1).toDouble(),
                minY: -1500, // -1500°/s
                maxY: 1500, // +1500°/s
                lineBarsData: [
                  // X轴陀螺仪
                  LineChartBarData(
                    spots: xSpots,
                    isCurved: true,
                    color: Colors.red,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                  // Y轴陀螺仪
                  LineChartBarData(
                    spots: ySpots,
                    isCurved: true,
                    color: Colors.green,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                  // Z轴陀螺仪
                  LineChartBarData(
                    spots: zSpots,
                    isCurved: true,
                    color: Colors.blue,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          // 传感器图例
          _buildGyroLegend(
            sensorId,
            dataList.isNotEmpty ? dataList.last : null,
          ),
        ],
      ),
    );
  }

  // 构建加速度图例
  Widget _buildAccelLegend(int sensorId, IMUDataPacket? latestData) {
    if (latestData == null) {
      return const SizedBox.shrink();
    }

    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceAround,
      children: [
        _buildLegendItem(
          'X轴',
          '${latestData.accelMg[0].toStringAsFixed(1)}mg',
          Colors.red,
        ),
        _buildLegendItem(
          'Y轴',
          '${latestData.accelMg[1].toStringAsFixed(1)}mg',
          Colors.green,
        ),
        _buildLegendItem(
          'Z轴',
          '${latestData.accelMg[2].toStringAsFixed(1)}mg',
          Colors.blue,
        ),
      ],
    );
  }

  // 更新 _buildMultiSensorCharts 方法
  Widget _buildMultiSensorCharts() {
    if (sensorDataMap.isEmpty) {
      return Container(
        height: 200,
        child: const Center(
          child: Text(
            '等待传感器数据...',
            style: TextStyle(fontSize: 16, color: Colors.grey),
          ),
        ),
      );
    }

    List<Widget> charts = [];

    // 为每个传感器创建图表
    sensorDataMap.forEach((sensorId, dataList) {
      if (dataList.isNotEmpty) {
        if (showAccelChart) {
          charts.add(_buildAccelChart(sensorId, dataList));
        } else if (showAngleChart) {
          charts.add(_buildSensorChart(sensorId, dataList));
        } else if (showGyroChart) {
          charts.add(_buildGyroChart(sensorId, dataList));
        }
        charts.add(const SizedBox(height: 16));
      }
    });

    if (charts.isEmpty) {
      return Container(
        height: 200,
        child: const Center(
          child: Text(
            '等待传感器数据...',
            style: TextStyle(fontSize: 16, color: Colors.grey),
          ),
        ),
      );
    }

    return Column(children: charts);
  }

  // 构建单个传感器的图表
  Widget _buildSensorChart(int sensorId, List<IMUDataPacket> dataList) {
    // 准备图表数据，只显示最近的数据点
    List<IMUDataPacket> recentData = dataList.length > maxDataPoints
        ? dataList.sublist(dataList.length - maxDataPoints)
        : dataList;

    List<FlSpot> pitchSpots = [];
    List<FlSpot> rollSpots = [];
    List<FlSpot> yawSpots = [];

    for (int i = 0; i < recentData.length; i++) {
      double x = i.toDouble();
      pitchSpots.add(FlSpot(x, recentData[i].anglePitch));
      rollSpots.add(FlSpot(x, recentData[i].angleRoll));
      yawSpots.add(FlSpot(x, recentData[i].angleYaw));
    }

    // 获取传感器颜色
    Color sensorColor = _getSensorColor(sensorId);

    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16),
      padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(
        border: Border.all(color: sensorColor.withOpacity(0.3)),
        borderRadius: BorderRadius.circular(8),
        color: sensorColor.withOpacity(0.05),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          // 传感器标题
          Row(
            children: [
              Container(
                width: 12,
                height: 12,
                decoration: BoxDecoration(
                  color: sensorColor,
                  shape: BoxShape.circle,
                ),
              ),
              const SizedBox(width: 8),
              Text(
                '传感器 ${sensorId.toString().padLeft(2, '0')} (${dataList.length}条数据)',
                style: TextStyle(
                  fontSize: 14,
                  fontWeight: FontWeight.bold,
                  color: sensorColor,
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          // 图表
          SizedBox(
            height: 180,
            child: LineChart(
              LineChartData(
                gridData: FlGridData(
                  show: true,
                  drawVerticalLine: true,
                  horizontalInterval: 30,
                  verticalInterval: 10,
                  getDrawingHorizontalLine: (value) {
                    return FlLine(
                      color: Colors.grey.withOpacity(0.3),
                      strokeWidth: 1,
                    );
                  },
                  getDrawingVerticalLine: (value) {
                    return FlLine(
                      color: Colors.grey.withOpacity(0.3),
                      strokeWidth: 1,
                    );
                  },
                ),
                titlesData: FlTitlesData(
                  show: true,
                  rightTitles: AxisTitles(
                    sideTitles: SideTitles(showTitles: false),
                  ),
                  topTitles: AxisTitles(
                    sideTitles: SideTitles(showTitles: false),
                  ),
                  bottomTitles: AxisTitles(
                    sideTitles: SideTitles(
                      showTitles: true,
                      reservedSize: 30,
                      interval: 10,
                      getTitlesWidget: (double value, TitleMeta meta) {
                        return SideTitleWidget(
                          axisSide: meta.axisSide,
                          child: Text(
                            value.toInt().toString(),
                            style: const TextStyle(fontSize: 10),
                          ),
                        );
                      },
                    ),
                  ),
                  leftTitles: AxisTitles(
                    sideTitles: SideTitles(
                      showTitles: true,
                      interval: 30,
                      reservedSize: 40,
                      getTitlesWidget: (double value, TitleMeta meta) {
                        return SideTitleWidget(
                          axisSide: meta.axisSide,
                          child: Text(
                            '${value.toInt()}°',
                            style: const TextStyle(fontSize: 10),
                          ),
                        );
                      },
                    ),
                  ),
                ),
                borderData: FlBorderData(
                  show: true,
                  border: Border.all(color: Colors.grey.withOpacity(0.3)),
                ),
                minX: 0,
                maxX: (recentData.length - 1).toDouble(),
                minY: -180,
                maxY: 180,
                lineBarsData: [
                  // 俯仰角线条
                  LineChartBarData(
                    spots: pitchSpots,
                    isCurved: true,
                    color: Colors.red,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                  // 横滚角线条
                  LineChartBarData(
                    spots: rollSpots,
                    isCurved: true,
                    color: Colors.green,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                  // 偏航角线条
                  LineChartBarData(
                    spots: yawSpots,
                    isCurved: true,
                    color: Colors.blue,
                    barWidth: 2,
                    isStrokeCapRound: true,
                    dotData: FlDotData(show: false),
                    belowBarData: BarAreaData(show: false),
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          // 传感器图例
          _buildSensorLegend(
            sensorId,
            dataList.isNotEmpty ? dataList.last : null,
          ),
        ],
      ),
    );
  }

  // 获取传感器颜色
  Color _getSensorColor(int sensorId) {
    List<Color> colors = [
      Colors.purple,
      Colors.orange,
      Colors.teal,
      Colors.pink,
      Colors.indigo,
      Colors.brown,
      Colors.cyan,
      Colors.lime,
    ];
    return colors[(sensorId - 1) % colors.length];
  }

  // 构建功能按钮组
  Widget _buildControlButtons() {
    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16),
      padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(
        border: Border.all(color: Colors.grey.withOpacity(0.3)),
        borderRadius: BorderRadius.circular(8),
        color: Colors.grey[50],
      ),
      child: Column(
        children: [
          // 录制状态指示器
          if (_isRecording || _isRecordingPaused) ...[
            Container(
              padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
              decoration: BoxDecoration(
                color: _isRecording
                    ? Colors.red.withOpacity(0.1)
                    : Colors.amber.withOpacity(0.1),
                borderRadius: BorderRadius.circular(20),
                border: Border.all(
                  color: _isRecording ? Colors.red : Colors.amber,
                  width: 1,
                ),
              ),
              child: Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  Icon(
                    _isRecording
                        ? Icons.fiber_manual_record
                        : Icons.pause_circle,
                    color: _isRecording ? Colors.red : Colors.amber,
                    size: 16,
                  ),
                  const SizedBox(width: 6),
                  Text(
                    _isRecording
                        ? '正在录制 (${sessionData.length}条数据)'
                        : '录制已暂停 (${sessionData.length}条数据)',
                    style: TextStyle(
                      color: _isRecording ? Colors.red : Colors.amber[800],
                      fontWeight: FontWeight.bold,
                      fontSize: 12,
                    ),
                  ),
                ],
              ),
            ),
            const SizedBox(height: 12),
            Container(
              margin: const EdgeInsets.symmetric(horizontal: 16),
              padding: const EdgeInsets.all(12),
              decoration: BoxDecoration(
                color: Colors.blue.withOpacity(0.05),
                border: Border.all(color: Colors.blue.withOpacity(0.3)),
                borderRadius: BorderRadius.circular(8),
              ),
              child: Row(
                mainAxisAlignment: MainAxisAlignment.center,
                children: [
                  const Icon(Icons.run_circle, color: Colors.blue, size: 20),
                  const SizedBox(width: 8),
                  Text(
                    _currentActivityType != null
                        ? '$_currentActivityType（可信度：${(_currentActivityProb! * 100).toStringAsFixed(1)}%）'
                        : '等待模型推理...',
                    style: TextStyle(
                      fontSize: 10,
                      fontWeight: FontWeight.bold,
                      color: _currentActivityType != null ? Colors.blue : Colors.grey,
                    ),
                  ),
                ],
              ),
            ),
            const SizedBox(height: 16),

          ],
          // 第一行：启动设备和停止设备
          Row(
            children: [
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: !_isDeviceStarted ? _startDevice : null,
                  icon: const Icon(Icons.power_settings_new, size: 18),
                  label: const Text('启动设备'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Colors.green,
                    foregroundColor: Colors.white,
                    padding: const EdgeInsets.symmetric(vertical: 12),
                  ),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: _isDeviceStarted ? _stopDevice : null,
                  icon: const Icon(Icons.stop, size: 18),
                  label: const Text('停止设备'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Colors.red,
                    foregroundColor: Colors.white,
                    padding: const EdgeInsets.symmetric(vertical: 12),
                  ),
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          // 第二行：录制控制按钮
          Row(
            children: [
              Expanded(
                child: ElevatedButton.icon(
                  onPressed:
                      _canStartRecording && !_isRecording && !_isRecordingPaused
                      ? _startRecording
                      : (_isRecording ? _pauseRecording : null),
                  icon: Icon(
                    _isRecording ? Icons.pause : Icons.fiber_manual_record,
                    size: 18,
                  ),
                  label: Text(_isRecording ? '暂停录制' : '开始录制'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: _isRecording
                        ? Colors.amber
                        : Colors.orange,
                    foregroundColor: Colors.white,
                    padding: const EdgeInsets.symmetric(vertical: 12),
                  ),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: _canStopRecording ? _stopRecording : null,
                  icon: const Icon(Icons.stop_circle, size: 18),
                  label: const Text('停止录制'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Colors.purple,
                    foregroundColor: Colors.white,
                    padding: const EdgeInsets.symmetric(vertical: 12),
                  ),
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          // 第三行：恢复录制按钮（全宽）
          SizedBox(
            width: double.infinity,
            child: ElevatedButton.icon(
              onPressed: _canResumeRecording ? _resumeRecording : null,
              icon: const Icon(Icons.play_circle, size: 18),
              label: const Text('恢复录制'),
              style: ElevatedButton.styleFrom(
                backgroundColor: Colors.blue,
                foregroundColor: Colors.white,
                padding: const EdgeInsets.symmetric(vertical: 12),
              ),
            ),
          ),

        ],
      ),
    );
  }

  // 构建传感器图例
  Widget _buildSensorLegend(int sensorId, IMUDataPacket? latestData) {
    if (latestData == null) {
      return const SizedBox.shrink();
    }

    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceAround,
      children: [
        _buildLegendItem(
          '俯仰角',
          '${latestData.anglePitch.toStringAsFixed(1)}°',
          Colors.red,
        ),
        _buildLegendItem(
          '横滚角',
          '${latestData.angleRoll.toStringAsFixed(1)}°',
          Colors.green,
        ),
        _buildLegendItem(
          '偏航角',
          '${latestData.angleYaw.toStringAsFixed(1)}°',
          Colors.blue,
        ),
      ],
    );
  }

  // 构建图例
  Widget _buildChartLegend() {
    if (sensorDataMap.isEmpty) {
      return const SizedBox.shrink();
    }

    List<Widget> legendItems = [];
    int totalDataPoints = 0;

    sensorDataMap.forEach((sensorId, dataList) {
      totalDataPoints += dataList.length;
      if (dataList.isNotEmpty) {
        Color sensorColor = _getSensorColor(sensorId);
        legendItems.add(
          Container(
            margin: const EdgeInsets.symmetric(vertical: 4),
            child: Row(
              children: [
                Container(
                  width: 12,
                  height: 12,
                  decoration: BoxDecoration(
                    color: sensorColor,
                    shape: BoxShape.circle,
                  ),
                ),
                const SizedBox(width: 8),
                Text(
                  '传感器 ${sensorId.toString().padLeft(2, '0')}: ${dataList.length}条数据',
                  style: TextStyle(
                    fontSize: 12,
                    color: sensorColor,
                    fontWeight: FontWeight.w500,
                  ),
                ),
              ],
            ),
          ),
        );
      }
    });

    return Container(
      padding: const EdgeInsets.all(16),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          const Text(
            '多传感器数据概览',
            style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold),
          ),
          const SizedBox(height: 8),
          ...legendItems,
          const SizedBox(height: 8),
          Text(
            '总数据点数量: $totalDataPoints',
            style: const TextStyle(fontSize: 12, color: Colors.grey),
          ),
        ],
      ),
    );
  }

  // 图例项构建方法
  Widget _buildLegendItem(String label, String value, Color color) {
    return Column(
      children: [
        Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Container(width: 12, height: 2, color: color),
            const SizedBox(width: 4),
            Text(label, style: const TextStyle(fontSize: 12)),
          ],
        ),
        const SizedBox(height: 2),
        Text(
          value,
          style: TextStyle(
            fontSize: 14,
            fontWeight: FontWeight.bold,
            color: color,
          ),
        ),
      ],
    );
  }

  // 显示提示信息
  void _showToast(String message) {
    if (mounted) {
      // ScaffoldMessenger.of(context).showSnackBar(
      //   SnackBar(content: Text(message), duration: const Duration(seconds: 1)),
      // );
    }
  }

  @override
  Widget build(BuildContext context) {
    return Container(
      height: MediaQuery.of(context).size.height * 0.9,
      decoration: const BoxDecoration(
        color: Colors.white,
        borderRadius: BorderRadius.vertical(top: Radius.circular(20)),
      ),
      child: Column(
        children: [
          // 顶部拖拽指示器
          Container(
            width: 40,
            height: 4,
            margin: const EdgeInsets.symmetric(vertical: 8),
            decoration: BoxDecoration(
              color: Colors.grey[300],
              borderRadius: BorderRadius.circular(2),
            ),
          ),

          // 输入框
          Padding(
            padding: const EdgeInsets.all(16.0),
            child: TextField(
              controller: _inputController,
              decoration: const InputDecoration(
                border: OutlineInputBorder(),
                labelText: "输入要发送的数据",
                hintText: "请输入数据",
              ),
            ),
          ),

          // 按钮组
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 16.0),
            child: Row(
              mainAxisAlignment: MainAxisAlignment.spaceEvenly,
              children: [
                ElevatedButton(
                  onPressed: _toggleDiscovery,
                  child: Text(isScanning ? "停止搜索" : "开始搜索"),
                ),
                ElevatedButton(
                  onPressed: isConnected ? _sendData : null,
                  child: const Text("发送数据"),
                ),
                ElevatedButton(
                  onPressed: isConnected ? _disconnectDevice : null,
                  child: const Text("断开连接"),
                ),
              ],
            ),
          ),

          const SizedBox(height: 16),

          // 可滚动内容区域
          Expanded(
            child: SingleChildScrollView(
              child: Column(
                children: [
                  // 设备搜索框
                  Container(
                    margin: const EdgeInsets.symmetric(horizontal: 16),
                    child: ValueListenableBuilder<TextEditingValue>(
                      valueListenable: _searchController,
                      builder: (context, value, child) {
                        return TextField(
                          controller: _searchController,
                          decoration: InputDecoration(
                            hintText: '搜索蓝牙设备...',
                            prefixIcon: const Icon(Icons.search, size: 20),
                            suffixIcon: value.text.isNotEmpty
                                ? IconButton(
                                    icon: const Icon(Icons.clear, size: 20),
                                    onPressed: _clearSearch,
                                  )
                                : null,
                            border: OutlineInputBorder(
                              borderRadius: BorderRadius.circular(8),
                              borderSide: BorderSide(
                                color: Colors.grey.shade300,
                              ),
                            ),
                            focusedBorder: OutlineInputBorder(
                              borderRadius: BorderRadius.circular(8),
                              borderSide: const BorderSide(color: Colors.blue),
                            ),
                            contentPadding: const EdgeInsets.symmetric(
                              horizontal: 16,
                              vertical: 12,
                            ),
                          ),
                        );
                      },
                    ),
                  ),

                  const SizedBox(height: 12),

                  // 设备列表
                  Container(
                    height: isConnected ? 120 : 200,
                    margin: const EdgeInsets.symmetric(horizontal: 16),
                    decoration: BoxDecoration(
                      border: Border.all(color: Colors.grey),
                      borderRadius: BorderRadius.circular(8),
                    ),
                    child: Column(
                      children: [
                        Container(
                          padding: const EdgeInsets.all(8),
                          decoration: BoxDecoration(
                            color: Colors.grey[100],
                            borderRadius: const BorderRadius.vertical(
                              top: Radius.circular(8),
                            ),
                          ),
                          child: Row(
                            children: [
                              const Icon(Icons.bluetooth, size: 16),
                              const SizedBox(width: 8),
                              Text(
                                '蓝牙设备列表 (${filteredDeviceList.length}/${deviceList.length})',
                                style: const TextStyle(
                                  fontWeight: FontWeight.bold,
                                ),
                              ),
                            ],
                          ),
                        ),
                        Expanded(
                          child: filteredDeviceList.isEmpty
                              ? Center(
                                  child: Text(
                                    deviceList.isEmpty
                                        ? '暂无设备\n点击"开始搜索"查找设备'
                                        : '未找到匹配的设备\n请尝试其他关键字',
                                    textAlign: TextAlign.center,
                                    style: const TextStyle(color: Colors.grey),
                                  ),
                                )
                              : ListView.builder(
                                  itemCount: filteredDeviceList.length,
                                  itemBuilder: (context, index) {
                                    BluetoothDevice device =
                                        filteredDeviceList[index];
                                    return ListTile(
                                      dense: true,
                                      title: Text(
                                        device.platformName.isNotEmpty
                                            ? device.platformName
                                            : "未知设备",
                                        style: const TextStyle(fontSize: 14),
                                      ),
                                      subtitle: Text(
                                        device.remoteId.toString(),
                                        style: const TextStyle(fontSize: 12),
                                      ),
                                      onTap: () => _connectToDevice(device),
                                      trailing: connectedDevice == device
                                          ? const Icon(
                                              Icons.check_circle,
                                              color: Colors.green,
                                              size: 20,
                                            )
                                          : const Icon(
                                              Icons.bluetooth_disabled,
                                              size: 16,
                                              color: Colors.grey,
                                            ),
                                    );
                                  },
                                ),
                        ),
                      ],
                    ),
                  ),

                  const SizedBox(height: 16),

                  // 数据传输区域
                  Row(
                    children: [
                      // 发送数据显示区域
                      Expanded(
                        child: Container(
                          height: 120,
                          margin: const EdgeInsets.only(left: 16, right: 8),
                          padding: const EdgeInsets.all(8),
                          decoration: BoxDecoration(
                            border: Border.all(color: Colors.grey),
                            borderRadius: BorderRadius.circular(8),
                          ),
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Row(
                                children: [
                                  const Icon(
                                    Icons.send,
                                    size: 14,
                                    color: Colors.blue,
                                  ),
                                  const SizedBox(width: 4),
                                  const Text(
                                    '发送数据',
                                    style: TextStyle(
                                      fontSize: 12,
                                      fontWeight: FontWeight.bold,
                                    ),
                                  ),
                                ],
                              ),
                              const Divider(height: 8),
                              Expanded(
                                child: SingleChildScrollView(
                                  child: Text(
                                    sendData,
                                    style: const TextStyle(fontSize: 10),
                                  ),
                                ),
                              ),
                            ],
                          ),
                        ),
                      ),

                      // 接收数据显示区域
                      Expanded(
                        child: Container(
                          height: 120,
                          margin: const EdgeInsets.only(left: 8, right: 16),
                          padding: const EdgeInsets.all(8),
                          decoration: BoxDecoration(
                            border: Border.all(color: Colors.grey),
                            borderRadius: BorderRadius.circular(8),
                          ),
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Row(
                                children: [
                                  const Icon(
                                    Icons.download,
                                    size: 14,
                                    color: Colors.green,
                                  ),
                                  const SizedBox(width: 4),
                                  const Text(
                                    '接收数据',
                                    style: TextStyle(
                                      fontSize: 12,
                                      fontWeight: FontWeight.bold,
                                    ),
                                  ),
                                ],
                              ),
                              const Divider(height: 8),
                              Expanded(
                                child: SingleChildScrollView(
                                  child: Text(
                                    receiveData,
                                    style: const TextStyle(fontSize: 10),
                                  ),
                                ),
                              ),
                            ],
                          ),
                        ),
                      ),
                    ],
                  ),

                  const SizedBox(height: 16),

                  // 清除日志按钮
                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 16.0),
                    child: SizedBox(
                      width: double.infinity,
                      child: ElevatedButton.icon(
                        onPressed: _clearLog,
                        icon: const Icon(Icons.clear_all, size: 16),
                        label: const Text("清除日志"),
                        style: ElevatedButton.styleFrom(
                          padding: const EdgeInsets.symmetric(vertical: 8),
                        ),
                      ),
                    ),
                  ),

                  // 功能按钮组（设备连接后显示）
                  if (isConnected) ...[
                    const SizedBox(height: 16),
                    const Divider(thickness: 1, indent: 16, endIndent: 16),
                    Container(
                      padding: const EdgeInsets.all(16),
                      child: Row(
                        mainAxisAlignment: MainAxisAlignment.center,
                        children: [
                          const Icon(Icons.control_camera, color: Colors.blue),
                          const SizedBox(width: 8),
                          const Text(
                            '设备控制',
                            style: TextStyle(
                              fontSize: 16,
                              fontWeight: FontWeight.bold,
                              color: Colors.blue,
                            ),
                          ),
                        ],
                      ),
                    ),
                    _buildControlButtons(),
                    const SizedBox(height: 20),
                  ],

                  // 角度数据图表区域
                  if (isConnected) ...[
                    const SizedBox(height: 16),
                    const Divider(thickness: 1, indent: 16, endIndent: 16),
                    Container(
                      padding: const EdgeInsets.all(16),
                      child: Row(
                        mainAxisAlignment: MainAxisAlignment.center,
                        children: [
                          const Icon(Icons.show_chart, color: Colors.blue),
                          const SizedBox(width: 8),
                          const Text(
                            '实时角度数据',
                            style: TextStyle(
                              fontSize: 16,
                              fontWeight: FontWeight.bold,
                              color: Colors.blue,
                            ),
                          ),
                        ],
                      ),
                    ),
                    _buildChartToggleButtons(), // 新增
                    _buildChartLegend(),
                    _buildMultiSensorCharts(),
                    const SizedBox(height: 20),
                  ],
                ],
              ),
            ),
          ),
        ],
      ),
    );
  }
}

