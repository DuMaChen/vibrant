import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:fl_chart/fl_chart.dart';
import 'package:path_provider/path_provider.dart';
import 'dart:io';
import 'dart:async';
import 'dart:convert';
import 'dart:math' as math;
import '../models/ble_segment.dart';
import '../models/imu_data_packet.dart';
import '../services/model_manager.dart';
import '../services/api_service.dart';
import '../services/upload_manager.dart';
import '../services/ble_manager_service.dart';

class BluetoothWidget extends StatefulWidget {
  const BluetoothWidget({super.key});

  @override
  State<BluetoothWidget> createState() => _BluetoothWidgetState();
}

class _BluetoothWidgetState extends State<BluetoothWidget> {
  List<BluetoothDevice> deviceList = [];
  List<BluetoothDevice> filteredDeviceList = [];
  BluetoothDevice? connectedDevice;
  bool isScanning = false;
  bool isConnected = false;

  final TextEditingController _inputController = TextEditingController();
  final TextEditingController _searchController = TextEditingController();
  String sendData = "显示发送的数据";
  String receiveData = "显示接收的数据";

  final BleManager _bleManager = BleManager();

  List<AngleDataPoint> angleDataPoints = [];
  List<AccelDataPoint> accelDataPoints = [];
  IMUDataPacket? latestIMUData;
  List<IMUDataPacket> sessionData = [];
  Map<int, List<IMUDataPacket>> sensorDataMap = {};
  Map<int, List<ImuDataFrame>> _rawFramesMap = {};
  Map<int, IMUDataPacket> _latestSensorData = {};
  Timer? _predictionTimer;
  int _requiredSensorCount = 2;
  DateTime? connectionStartTime;
  String? currentDeviceId;
  StreamSubscription<List<ScanResult>>? _scanSubscription;

  static const int maxDataPoints = 50;
  Timer? _chartUpdateTimer;
  bool showAccelChart = true;
  bool showAngleChart = false;
  bool showGyroChart = false;

  bool _isRecording = false;
  bool _isDeviceStarted = false;
  bool _isRecordingPaused = false;
  bool _canStartRecording = false;
  bool _canStopRecording = false;
  bool _canResumeRecording = false;
  bool _isCalibrating = false;
  bool _isCalibrated = false;

  CommandResult? _lastCommandResult;
  int _activeNodeCount = 0;
  BleHealthData? _lastHealthData;

  ModelManager? _modelManager;
  String? _currentActivityType;
  double? _currentActivityProb;

  @override
  void initState() {
    super.initState();
    filteredDeviceList = deviceList;
    _searchController.addListener(_filterDevices);
    _searchController.text = "ESP32-S3-RF-BLE";
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _checkPermissions();
      _initializeModel();
    });
  }

  @override
  void dispose() {
    _inputController.dispose();
    _searchController.dispose();
    _chartUpdateTimer?.cancel();
    _scanSubscription?.cancel();
    _modelManager?.dispose();
    _bleManager.disconnect();
    sessionData.clear();
    angleDataPoints.clear();
    _predictionTimer?.cancel();
    super.dispose();
  }

  void _filterDevices() {
    String searchText = _searchController.text.toLowerCase();
    setState(() {
      if (searchText.isEmpty) {
        filteredDeviceList = List.from(deviceList);
      } else {
        filteredDeviceList = deviceList.where((device) {
          String deviceName = device.platformName.toLowerCase();
          String deviceId = device.remoteId.toString().toLowerCase();
          return deviceName.contains(searchText) || deviceId.contains(searchText);
        }).toList();
      }
    });
  }

  void _clearSearch() {
    _searchController.clear();
  }

  Future<void> _initializeModel() async {
    try {
      _modelManager = ModelManager();
      await _modelManager!.initialize();
    } catch (e) {
      debugPrint('模型管理器初始化失败: $e');
    }
  }

  Future<bool> _checkPermissions() async {
    try {
      bool isBluetoothOn = await FlutterBluePlus.isOn;
      if (!isBluetoothOn) {
        _showToast("请先开启蓝牙");
        return false;
      }

      Map<Permission, PermissionStatus> statuses = await [
        Permission.bluetoothScan,
        Permission.bluetoothConnect,
        Permission.bluetoothAdvertise,
        Permission.location,
      ].request();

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
      debugPrint('权限检查失败: $e');
      return false;
    }
  }

  Future<void> _toggleDiscovery() async {
    if (isScanning) {
      try {
        await FlutterBluePlus.stopScan();
        await _scanSubscription?.cancel();
        setState(() {
          isScanning = false;
        });
        _showToast("搜索设备结束!");
      } catch (e) {
        debugPrint('停止扫描失败: $e');
      }
    } else {
      bool hasPermissions = await _checkPermissions();
      if (!hasPermissions) return;

      try {
        setState(() {
          deviceList.clear();
          filteredDeviceList.clear();
          isScanning = true;
        });
        _showToast("搜索设备开始...");

        await FlutterBluePlus.startScan(timeout: const Duration(seconds: 10));

        _scanSubscription = FlutterBluePlus.scanResults.listen(
          (results) {
            for (ScanResult result in results) {
              if (!deviceList.contains(result.device) && result.device.platformName.isNotEmpty) {
                setState(() {
                  deviceList.add(result.device);
                });
                _filterDevices();
              }
            }
          },
          onError: (error) {
            debugPrint('扫描结果监听错误: $error');
            setState(() {
              isScanning = false;
            });
          },
        );

        Future.delayed(const Duration(seconds: 10), () {
          if (mounted && isScanning) {
            setState(() {
              isScanning = false;
            });
            _showToast("搜索设备结束!");
          }
        });
      } catch (e) {
        debugPrint('开始扫描失败: $e');
        setState(() {
          isScanning = false;
        });
      }
    }
  }

  Future<void> _connectToDevice(BluetoothDevice device) async {
    try {
      _bleManager.onImuData = _onImuDataReceived;
      _bleManager.onHealthStatus = (health) {
        setState(() {
          _lastHealthData = health;
          _activeNodeCount = health.activeNodes;
          _updateStateFromEsp32(health.sysState);
        });
      };
      _bleManager.onCommandResultChanged = (result) {
        setState(() {
          _lastCommandResult = result;
        });
      };
      _bleManager.onDisconnected = () {
        setState(() {
          isConnected = false;
          connectedDevice = null;
          _isDeviceStarted = false;
          _isRecording = false;
          _isRecordingPaused = false;
          _canStartRecording = false;
          _canStopRecording = false;
          _canResumeRecording = false;
        });
        _showToast("设备已断开连接");
      };
      _bleManager.onCommLog = (log) {
        if (mounted) {
          setState(() {
            if (log.startsWith('→')) {
              if (sendData == "显示发送的数据") {
                sendData = log;
              } else if (sendData.length > 2000) {
                sendData = log;
              } else {
                sendData += '\n$log';
              }
            } else {
              if (receiveData == "显示接收的数据") {
                receiveData = log;
              } else if (receiveData.length > 2000) {
                receiveData = log;
              } else {
                receiveData += '\n$log';
              }
            }
          });
        }
      };

      await _bleManager.connect(device);

      setState(() {
        connectedDevice = device;
        isConnected = true;
        connectionStartTime = DateTime.now();
        currentDeviceId = device.remoteId.toString();
      });

      _showToast("连接成功，MTU: ${_bleManager.negotiatedMtu ?? '默认'}");
    } catch (e) {
      debugPrint('连接失败: $e');
      _showToast("连接失败: $e");
    }
  }

  Future<void> _disconnectDevice() async {
    await _saveSessionData();
    await _bleManager.disconnect();
    setState(() {
      connectedDevice = null;
      isConnected = false;
      _isDeviceStarted = false;
      _isRecording = false;
      _isRecordingPaused = false;
      _canStartRecording = false;
      _canStopRecording = false;
      _canResumeRecording = false;
      _activeNodeCount = 0;
      _lastHealthData = null;
      _lastCommandResult = null;
    });
    _showToast("设备已断开连接，数据已保存");
  }

  void _onImuDataReceived(BleDataStreamPacket packet) {
    for (final frame in packet.frames) {
      if (_isRecording) {
        _rawFramesMap.putIfAbsent(frame.nodeId, () => []);
        _rawFramesMap[frame.nodeId]!.add(frame);
        if (_rawFramesMap[frame.nodeId]!.length > 10000) {
          _rawFramesMap[frame.nodeId] = _rawFramesMap[frame.nodeId]!.sublist(_rawFramesMap[frame.nodeId]!.length - 8000);
        }
      }
      final imuPacket = _convertImuFrameToPacket(frame);
      if (imuPacket != null) {
        _processIMUDataBySensor(imuPacket);
      }
    }
  }

  IMUDataPacket? _convertImuFrameToPacket(ImuDataFrame frame) {
    try {
      final accelRaw = frame.accel.map((v) => v.toInt()).toList();
      final gyroRaw = frame.gyro.map((v) => v.toInt()).toList();

      final w = frame.quat.w;
      final x = frame.quat.x;
      final y = frame.quat.y;
      final z = frame.quat.z;

      double anglePitch;
      double angleRoll;
      double angleYaw;

      if (w == 0.0 && x == 0.0 && y == 0.0 && z == 0.0) {
        anglePitch = 0.0;
        angleRoll = 0.0;
        angleYaw = 0.0;
      } else {
        final sinp = (-2 * (x * z - w * y)).clamp(-1.0, 1.0);
        anglePitch = -math.asin(sinp) * 180 / math.pi;
        angleRoll = math.atan2(2 * (y * z + w * x), -2 * (x * x + y * y) + 1) * 180 / math.pi;
        angleYaw = -math.atan2(2 * (x * y + w * z), -2 * (y * y + z * z) + 1) * 180 / math.pi;
      }

      return IMUDataPacket(
        pktSeq: frame.seqNum,
        dataFlag: 0xF1,
        sensorId: frame.nodeId,
        gyroRaw: gyroRaw,
        accelRaw: accelRaw,
        anglePitch: anglePitch,
        angleRoll: angleRoll,
        angleYaw: angleYaw,
        timestamp: frame.localTimeDelta,
        receivedTime: DateTime.now(),
      );
    } catch (e) {
      debugPrint('IMU帧转换错误: $e');
      return null;
    }
  }

  Future<void> _startDevice() async {
    final success = await _bleManager.resetDevice();
    if (success) {
      setState(() {
        _isDeviceStarted = true;
        _canStartRecording = true;
        _canStopRecording = false;
        _canResumeRecording = false;
      });
      _showToast("设备已启动（复位+节点发现）");
    } else {
      setState(() {
        _isDeviceStarted = true;
        _canStartRecording = true;
      });
      _showToast("复位指令已发送，等待节点发现完成");
    }
  }

  Future<void> _stopDevice() async {
    final success = await _bleManager.emergencyStop();
    if (success) {
      setState(() {
        _isDeviceStarted = false;
        _isRecording = false;
        _isRecordingPaused = false;
        _canStartRecording = false;
        _canStopRecording = false;
        _canResumeRecording = false;
      });
      _showToast("设备已停止");
    } else {
      _showToast("设备停止失败");
    }
  }

  Future<void> _startRecording() async {
    final success = await _bleManager.startRecording();
    if (success) {
      setState(() {
        _isRecording = true;
        _isRecordingPaused = false;
        _canStartRecording = false;
        _canStopRecording = true;
        _canResumeRecording = false;
      });
      _showToast("开始录制");
    } else {
      _showToast("开始录制失败");
    }
  }

  Future<void> _pauseRecording() async {
    final success = await _bleManager.pauseRecording();
    if (success) {
      setState(() {
        _isRecording = false;
        _isRecordingPaused = true;
        _canStartRecording = false;
        _canStopRecording = true;
        _canResumeRecording = true;
      });
      _showToast("录制已暂停");
    } else {
      _showToast("暂停录制失败");
    }
  }

  Future<void> _stopRecording() async {
    final success = await _bleManager.stopRecording();
    if (success) {
      await _saveRecordingData();
      setState(() {
        _isRecording = false;
        _isRecordingPaused = false;
        _canStartRecording = true;
        _canStopRecording = false;
        _canResumeRecording = false;
        _rawFramesMap.clear();
      });
      _showToast("录制已停止，数据已保存");
    } else {
      _showToast("停止录制失败");
    }
  }

  Future<void> _resumeRecording() async {
    final success = await _bleManager.resumeRecording();
    if (success) {
      setState(() {
        _isRecording = true;
        _isRecordingPaused = false;
        _canStartRecording = false;
        _canStopRecording = true;
        _canResumeRecording = false;
      });
      _showToast("录制已恢复");
    } else {
      _showToast("恢复录制失败");
    }
  }

  Future<void> _performCalibration() async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('传感器校准'),
        content: const Text(
          '请保持"双手自然下垂，掌心贴大腿"的标准姿势，\n'
          '然后点击【开始校准】按钮。',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          ElevatedButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('开始校准'),
          ),
        ],
      ),
    );

    if (confirmed != true) return;

    setState(() => _isCalibrating = true);

    final success = await _bleManager.calibrate();

    setState(() {
      _isCalibrating = false;
      _isCalibrated = success;
    });

    if (success) {
      _showToast('校准成功！基准数据已缓存');
    } else {
      _showToast('校准失败，请重试');
    }
  }

  void _sendData() async {
    if (!isConnected) return;
    final text = _inputController.text.trim();
    if (text.isEmpty) return;

    _appendToSendData("发送: $text");
    _inputController.clear();
  }

  void _appendToSendData(String data) {
    setState(() {
      if (sendData == "显示发送的数据") {
        sendData = data;
      } else {
        sendData += "\n$data";
      }
    });
  }

  void _clearLog() {
    setState(() {
      sendData = "显示发送的数据";
      receiveData = "显示接收的数据";
    });
  }

  void _processIMUDataBySensor(IMUDataPacket data) {
    try {
      setState(() {
        latestIMUData = data;
        if (_isRecording) {
          if (sessionData.length > 10000) {
            sessionData = sessionData.sublist(sessionData.length - 8000);
          }
          sessionData.add(data);
          int sensorId = data.sensorId;
          if (!sensorDataMap.containsKey(sensorId)) {
            sensorDataMap[sensorId] = [];
          }
          sensorDataMap[sensorId]!.add(data);
          if (sensorDataMap[sensorId]!.length > 5000) {
            sensorDataMap[sensorId] = sensorDataMap[sensorId]!.sublist(sensorDataMap[sensorId]!.length - 4000);
          }
        }

        _latestSensorData[data.sensorId] = data;

        _predictionTimer?.cancel();
        _predictionTimer = Timer(const Duration(milliseconds: 50), () {
          if (_latestSensorData.length >= _requiredSensorCount) {
            _performPredictionWithAllSensors().catchError((error) {
              debugPrint('预测过程中发生错误: $error');
            });
          }
        });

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
      debugPrint('处理传感器数据出错: $e');
    }
  }

  Future<void> _performPredictionWithAllSensors() async {
    if (_latestSensorData.isEmpty || _latestSensorData.length != 2) return;

    Map<String, dynamic>? finalPrediction;
    List<int> sortedSensorIds = _latestSensorData.keys.toList()..sort();

    for (int sensorId in sortedSensorIds) {
      IMUDataPacket data = _latestSensorData[sensorId]!;
      List<double> singleSensorFeatures = _extract6AxisFeatures(data);

      Map<String, dynamic>? predictionResult = await _predictWithModel(singleSensorFeatures);
      if (predictionResult != null) {
        finalPrediction = predictionResult;
      }
    }

    if (finalPrediction != null) {
      final className = finalPrediction['predicted_class'];
      final probability = finalPrediction['max_probability'];
      _updatePredictionUI(className, probability);
    }
  }

  void _updatePredictionUI(String className, double probability) {
    if ((_currentActivityType != className) || (probability > 0.5 && (_currentActivityProb == null || (probability - _currentActivityProb!).abs() > 0.1))) {
      setState(() {
        _currentActivityType = className;
        _currentActivityProb = probability;
      });
    }
  }

  void _updateStateFromEsp32(int sysState) {
    switch (sysState) {
      case SysState.ESP32_STATE_NOT_INITIALIZED:
      case SysState.ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED:
        _isDeviceStarted = false;
        _isRecording = false;
        _isRecordingPaused = false;
        _canStartRecording = false;
        _canStopRecording = false;
        _canResumeRecording = false;
        break;
      case SysState.ESP32_STATE_BEACONING:
        _isDeviceStarted = true;
        _isRecording = false;
        _isRecordingPaused = false;
        _canStartRecording = true;
        _canStopRecording = false;
        _canResumeRecording = false;
        break;
      case SysState.ESP32_STATE_RECORDING:
        _isDeviceStarted = true;
        _isRecording = true;
        _isRecordingPaused = false;
        _canStartRecording = false;
        _canStopRecording = true;
        _canResumeRecording = false;
        break;
      case SysState.ESP32_STATE_PAUSED:
        _isDeviceStarted = true;
        _isRecording = false;
        _isRecordingPaused = true;
        _canStartRecording = false;
        _canStopRecording = true;
        _canResumeRecording = true;
        break;
      case SysState.ESP32_STATE_DISCONNECTED:
      case SysState.ESP32_STATE_ERROR:
        _isDeviceStarted = false;
        _isRecording = false;
        _isRecordingPaused = false;
        _canStartRecording = false;
        _canStopRecording = false;
        _canResumeRecording = false;
        break;
    }
  }

  void _throttleChartUpdate() {
    _chartUpdateTimer?.cancel();
    _chartUpdateTimer = Timer(const Duration(milliseconds: 100), () {
      if (mounted) {
        setState(() {});
      }
    });
  }

  List<double> _extract6AxisFeatures(IMUDataPacket data) {
    return [
      data.gyroDps[0].toDouble(),
      data.gyroDps[1].toDouble(),
      data.gyroDps[2].toDouble(),
      data.accelMg[0].toDouble(),
      data.accelMg[1].toDouble(),
      data.accelMg[2].toDouble(),
    ];
  }

  Future<Map<String, dynamic>?> _predictWithModel(List<double> inputData) async {
    if (_modelManager == null || !_modelManager!.isModelLoaded) {
      return null;
    }
    return await _modelManager!.predict(inputData);
  }

  Future<void> _saveRecordingData() async {
    if (_rawFramesMap.isEmpty && sensorDataMap.isEmpty) {
      _showToast('没有录制数据需要保存');
      return;
    }

    try {
      String timestamp = DateTime.now().millisecondsSinceEpoch.toString();
      String deviceIdClean = currentDeviceId?.replaceAll(':', '').replaceAll('-', '') ?? 'unknown';
      String baseFileName = '${timestamp}_${deviceIdClean}_multisensor_recording';

      Directory appDocDir;
      try {
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        appDocDir = await getApplicationSupportDirectory();
      }

      Directory dataDir = Directory('${appDocDir.path}/multisensor_recordings');
      if (!await dataDir.exists()) {
        await dataDir.create(recursive: true);
      }

      int totalDataPoints = 0;
      _rawFramesMap.forEach((nodeId, frameList) {
        totalDataPoints += frameList.length;
      });

      await _saveAsCSV(dataDir, baseFileName, totalDataPoints);
      await _saveAsJSON(dataDir, baseFileName, totalDataPoints);
      await _saveAsText(dataDir, baseFileName, totalDataPoints);

      if (mounted) {
        _showToast('多传感器数据已保存: $totalDataPoints条记录');
      }

      String csvFilePath = '${dataDir.path}/$baseFileName.csv';
      await _uploadRecordedData(csvFilePath, totalDataPoints);
    } catch (e) {
      debugPrint('保存录制数据失败: $e');
    }
  }

  Future<void> _uploadRecordedData(String filePath, int totalDataPoints) async {
    try {
      final token = await ApiService.getToken();
      if (token == null) return;

      UploadManager().startUpload(
        filePath,
        fields: {'description': '蓝牙录制数据 - $totalDataPoints 条记录'},
        onProgress: (progress) {},
        onComplete: (result) {
          if (mounted) _showToast('数据已上传到服务器');
        },
        onError: (error) {
          debugPrint('上传数据失败: $error');
        },
      );
    } catch (e) {
      debugPrint('上传数据准备失败: $e');
    }
  }

  Future<void> _saveAsCSV(Directory dataDir, String baseFileName, int totalDataPoints) async {
    File csvFile = File('${dataDir.path}/$baseFileName.csv');
    StringBuffer csvContent = StringBuffer();

    csvContent.writeln('# 多传感器IMU录制数据文件 (CSV格式)');
    csvContent.writeln('# 录制时间: ${DateTime.now().toIso8601String()}');
    csvContent.writeln('# 设备ID: $currentDeviceId');
    csvContent.writeln('# 传感器数量: ${_rawFramesMap.length}');
    csvContent.writeln('# 总数据点数量: $totalDataPoints');

    final calibration = _bleManager.calibrationData;
    if (calibration != null) {
      csvContent.writeln(calibration.toCsvRow());
    }

    csvContent.writeln(ImuDataFrame.csvHeader());

    List<int> sortedNodeIds = _rawFramesMap.keys.toList()..sort();
    for (int nodeId in sortedNodeIds) {
      List<ImuDataFrame> frameList = _rawFramesMap[nodeId]!;
      for (ImuDataFrame frame in frameList) {
        csvContent.writeln(frame.toCsvString());
      }
    }

    await csvFile.writeAsString(csvContent.toString());
  }

  Future<void> _saveAsJSON(Directory dataDir, String baseFileName, int totalDataPoints) async {
    File jsonFile = File('${dataDir.path}/$baseFileName.json');

    Map<String, dynamic> jsonData = {
      'metadata': {
        'recordingTime': DateTime.now().toIso8601String(),
        'deviceId': currentDeviceId,
        'sensorCount': sensorDataMap.length,
        'totalDataPoints': totalDataPoints,
        'format': 'JSON',
      },
      'sensors': {},
    };

    sensorDataMap.forEach((sensorId, dataList) {
      List<Map<String, dynamic>> sensorDataJson = [];
      for (IMUDataPacket data in dataList) {
        sensorDataJson.add({
          'timestamp': data.receivedTime.toIso8601String(),
          'accelerometer': {'x': data.accelRaw[0], 'y': data.accelRaw[1], 'z': data.accelRaw[2]},
          'gyroscope': {'x': data.gyroRaw[0], 'y': data.gyroRaw[1], 'z': data.gyroRaw[2]},
          'angles': {'pitch': data.anglePitch, 'roll': data.angleRoll, 'yaw': data.angleYaw},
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
  }

  Future<void> _saveAsText(Directory dataDir, String baseFileName, int totalDataPoints) async {
    File txtFile = File('${dataDir.path}/$baseFileName.txt');
    StringBuffer txtContent = StringBuffer();

    txtContent.writeln('=== 多传感器MPU9250录制数据文件 ===');
    txtContent.writeln('录制时间: ${DateTime.now().toIso8601String()}');
    txtContent.writeln('设备ID: $currentDeviceId');
    txtContent.writeln('传感器数量: ${sensorDataMap.length}');
    txtContent.writeln('总数据点数量: $totalDataPoints');
    txtContent.writeln('');

    List<int> sortedSensorIds = sensorDataMap.keys.toList()..sort();
    for (int sensorId in sortedSensorIds) {
      List<IMUDataPacket> dataList = sensorDataMap[sensorId]!;
      txtContent.writeln('--- 传感器 ${sensorId.toString().padLeft(2, '0')} (${dataList.length}条数据) ---');
      for (int i = 0; i < dataList.length; i++) {
        IMUDataPacket data = dataList[i];
        txtContent.writeln('数据点 ${(i + 1).toStringAsFixed(0).padLeft(4, '0')}:');
        txtContent.writeln('  时间戳: ${data.receivedTime.toIso8601String()}');
        txtContent.writeln('  加速度计: X=${data.accelRaw[0]}, Y=${data.accelRaw[1]}, Z=${data.accelRaw[2]}');
        txtContent.writeln('  陀螺仪:   X=${data.gyroRaw[0]}, Y=${data.gyroRaw[1]}, Z=${data.gyroRaw[2]}');
        txtContent.writeln('');
      }
    }

    await txtFile.writeAsString(txtContent.toString());
  }

  Future<void> _saveSessionData() async {
    if (sessionData.isEmpty || connectionStartTime == null || currentDeviceId == null) return;

    try {
      String timestamp = connectionStartTime!.millisecondsSinceEpoch.toString();
      String deviceIdClean = currentDeviceId!.replaceAll(':', '').replaceAll('-', '');
      String fileName = '${timestamp}_$deviceIdClean.dat';

      Directory appDocDir;
      try {
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        appDocDir = await getApplicationSupportDirectory();
      }

      Directory dataDir = Directory('${appDocDir.path}/mpu9250_data');
      if (!await dataDir.exists()) {
        await dataDir.create(recursive: true);
      }

      File file = File('${dataDir.path}/$fileName');
      StringBuffer csvContent = StringBuffer();
      csvContent.writeln('# MPU9250传感器数据文件');
      csvContent.writeln('# 连接时间: ${connectionStartTime!.toIso8601String()}');
      csvContent.writeln('# 设备ID: $currentDeviceId');
      csvContent.writeln('# 数据点数量: ${sessionData.length}');
      csvContent.writeln(IMUDataPacket.csvHeader());

      for (IMUDataPacket data in sessionData) {
        csvContent.writeln(data.toCsvString());
      }

      await file.writeAsString(csvContent.toString());
    } catch (e) {
      debugPrint('保存数据失败: $e');
    }
  }

  // ==================== UI构建 ====================

  Widget _buildCommandStatusPanel() {
    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16),
      padding: const EdgeInsets.all(12),
      decoration: BoxDecoration(
        color: Colors.grey[50],
        border: Border.all(color: Colors.grey.withOpacity(0.3)),
        borderRadius: BorderRadius.circular(8),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              const Icon(Icons.terminal, size: 16, color: Colors.blue),
              const SizedBox(width: 6),
              const Text(
                '通信状态',
                style: TextStyle(fontSize: 13, fontWeight: FontWeight.bold, color: Colors.blue),
              ),
            ],
          ),
          const SizedBox(height: 8),
          Row(
            children: [
              Expanded(
                child: _buildStatusItem(
                  '上次指令',
                  _lastCommandResult != null
                      ? _lastCommandResult!.cmdTypeName
                      : '--',
                  _getCommandStatusColor(),
                ),
              ),
              const SizedBox(width: 8),
              Expanded(
                child: _buildStatusItem(
                  '执行结果',
                  _lastCommandResult != null
                      ? _lastCommandResult!.statusText
                      : '--',
                  _getCommandStatusColor(),
                ),
              ),
              const SizedBox(width: 8),
              Expanded(
                child: _buildStatusItem(
                  '响应节点',
                  '$_activeNodeCount',
                  _activeNodeCount > 0 ? Colors.green : Colors.grey,
                ),
              ),
            ],
          ),
          if (_lastHealthData != null) ...[
            const SizedBox(height: 6),
            Row(
              children: [
                Expanded(
                  child: _buildStatusItem(
                    '设备状态',
                    _lastHealthData!.sysStateText,
                    _getSysStateColor(_lastHealthData!.sysState),
                  ),
                ),
                const SizedBox(width: 8),
                Expanded(
                  child: _buildStatusItem(
                    'MTU',
                    '${_bleManager.negotiatedMtu ?? "--"}',
                    Colors.grey,
                  ),
                ),
                const SizedBox(width: 8),
                Expanded(child: Container()),
              ],
            ),
          ],
        ],
      ),
    );
  }

  Widget _buildStatusItem(String label, String value, Color color) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Text(label, style: const TextStyle(fontSize: 10, color: Colors.grey)),
        const SizedBox(height: 2),
        Text(
          value,
          style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold, color: color),
          overflow: TextOverflow.ellipsis,
        ),
      ],
    );
  }

  Color _getCommandStatusColor() {
    if (_lastCommandResult == null) return Colors.grey;
    switch (_lastCommandResult!.status) {
      case CommandStatus.idle:
        return Colors.grey;
      case CommandStatus.pending:
        return Colors.orange;
      case CommandStatus.success:
        return Colors.green;
      case CommandStatus.failed:
        return Colors.red;
      case CommandStatus.conflict:
        return Colors.deepOrange;
      case CommandStatus.timeout:
        return Colors.amber;
    }
  }

  Color _getSysStateColor(int sysState) {
    switch (sysState) {
      case SysState.ESP32_STATE_BEACONING:
        return Colors.green;
      case SysState.ESP32_STATE_RECORDING:
        return Colors.blue;
      case SysState.ESP32_STATE_PAUSED:
        return Colors.orange;
      case SysState.ESP32_STATE_ERROR:
        return Colors.red;
      default:
        return Colors.grey;
    }
  }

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

  Widget _buildAccelChart(int sensorId, List<IMUDataPacket> dataList) {
    List<IMUDataPacket> recentData = dataList.length > maxDataPoints
        ? dataList.sublist(dataList.length - maxDataPoints)
        : dataList;

    List<FlSpot> xSpots = [];
    List<FlSpot> ySpots = [];
    List<FlSpot> zSpots = [];

    for (int i = 0; i < recentData.length; i++) {
      double x = i.toDouble();
      xSpots.add(FlSpot(x, recentData[i].accelMg[0] / 1000.0));
      ySpots.add(FlSpot(x, recentData[i].accelMg[1] / 1000.0));
      zSpots.add(FlSpot(x, recentData[i].accelMg[2] / 1000.0));
    }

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
          Row(
            children: [
              Container(width: 12, height: 12, decoration: BoxDecoration(color: sensorColor, shape: BoxShape.circle)),
              const SizedBox(width: 8),
              Text(
                '传感器 ${sensorId.toString().padLeft(2, '0')} - 加速度 (${dataList.length}条)',
                style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: sensorColor),
              ),
            ],
          ),
          const SizedBox(height: 12),
          SizedBox(
            height: 180,
            child: LineChart(
              LineChartData(
                gridData: FlGridData(show: true, drawVerticalLine: true, horizontalInterval: 2, verticalInterval: 10,
                  getDrawingHorizontalLine: (value) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1),
                  getDrawingVerticalLine: (value) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1),
                ),
                titlesData: FlTitlesData(
                  show: true,
                  rightTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
                  topTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
                  bottomTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, reservedSize: 30, interval: 10,
                    getTitlesWidget: (value, meta) => SideTitleWidget(axisSide: meta.axisSide, child: Text(value.toInt().toString(), style: const TextStyle(fontSize: 10))),
                  )),
                  leftTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, interval: 2, reservedSize: 40,
                    getTitlesWidget: (value, meta) => SideTitleWidget(axisSide: meta.axisSide, child: Text('${value.toStringAsFixed(1)}g', style: const TextStyle(fontSize: 9))),
                  )),
                ),
                borderData: FlBorderData(show: true, border: Border.all(color: Colors.grey.withOpacity(0.3))),
                minX: 0, maxX: (recentData.length - 1).toDouble(), minY: -10, maxY: 10,
                lineBarsData: [
                  LineChartBarData(spots: xSpots, isCurved: true, color: Colors.red, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                  LineChartBarData(spots: ySpots, isCurved: true, color: Colors.green, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                  LineChartBarData(spots: zSpots, isCurved: true, color: Colors.blue, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          _buildAccelLegend(sensorId, dataList.isNotEmpty ? dataList.last : null),
        ],
      ),
    );
  }

  Widget _buildGyroLegend(int sensorId, IMUDataPacket? latestData) {
    if (latestData == null) return const SizedBox.shrink();
    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceAround,
      children: [
        _buildLegendItem('X轴', '${latestData.gyroDps[0].toStringAsFixed(1)}°/s', Colors.red),
        _buildLegendItem('Y轴', '${latestData.gyroDps[1].toStringAsFixed(1)}°/s', Colors.green),
        _buildLegendItem('Z轴', '${latestData.gyroDps[2].toStringAsFixed(1)}°/s', Colors.blue),
      ],
    );
  }

  Widget _buildGyroChart(int sensorId, List<IMUDataPacket> dataList) {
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
          Row(
            children: [
              Container(width: 12, height: 12, decoration: BoxDecoration(color: sensorColor, shape: BoxShape.circle)),
              const SizedBox(width: 8),
              Text(
                '传感器 ${sensorId.toString().padLeft(2, '0')} - 陀螺仪 (${dataList.length}条)',
                style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: sensorColor),
              ),
            ],
          ),
          const SizedBox(height: 12),
          SizedBox(
            height: 180,
            child: LineChart(
              LineChartData(
                gridData: FlGridData(show: true, drawVerticalLine: true, horizontalInterval: 50, verticalInterval: 10,
                  getDrawingHorizontalLine: (value) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1),
                  getDrawingVerticalLine: (value) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1),
                ),
                titlesData: FlTitlesData(
                  show: true,
                  rightTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
                  topTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
                  bottomTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, reservedSize: 30, interval: 20,
                    getTitlesWidget: (value, meta) => SideTitleWidget(axisSide: meta.axisSide, child: Text(value.toInt().toString(), style: const TextStyle(fontSize: 10))),
                  )),
                  leftTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, interval: 50, reservedSize: 42,
                    getTitlesWidget: (value, meta) => SideTitleWidget(axisSide: meta.axisSide, child: Text('${value.toInt()}°/s', style: const TextStyle(fontSize: 10))),
                  )),
                ),
                borderData: FlBorderData(show: true, border: Border.all(color: Colors.grey.withOpacity(0.3))),
                minX: 0, maxX: (recentData.length - 1).toDouble(), minY: -200, maxY: 200,
                lineBarsData: [
                  LineChartBarData(spots: xSpots, isCurved: true, color: Colors.red, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                  LineChartBarData(spots: ySpots, isCurved: true, color: Colors.green, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                  LineChartBarData(spots: zSpots, isCurved: true, color: Colors.blue, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          _buildGyroLegend(sensorId, dataList.isNotEmpty ? dataList.last : null),
        ],
      ),
    );
  }

  Widget _buildAccelLegend(int sensorId, IMUDataPacket? latestData) {
    if (latestData == null) return const SizedBox.shrink();
    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceAround,
      children: [
        _buildLegendItem('X轴', '${(latestData.accelMg[0] / 1000.0).toStringAsFixed(3)}g', Colors.red),
        _buildLegendItem('Y轴', '${(latestData.accelMg[1] / 1000.0).toStringAsFixed(3)}g', Colors.green),
        _buildLegendItem('Z轴', '${(latestData.accelMg[2] / 1000.0).toStringAsFixed(3)}g', Colors.blue),
      ],
    );
  }

  Widget _buildMultiSensorCharts() {
    if (sensorDataMap.isEmpty) {
      return Container(
        height: 200,
        child: const Center(child: Text('等待传感器数据...', style: TextStyle(fontSize: 16, color: Colors.grey))),
      );
    }

    List<Widget> charts = [];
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
        child: const Center(child: Text('等待传感器数据...', style: TextStyle(fontSize: 16, color: Colors.grey))),
      );
    }

    return Column(children: charts);
  }

  Widget _buildSensorChart(int sensorId, List<IMUDataPacket> dataList) {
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
          Row(
            children: [
              Container(width: 12, height: 12, decoration: BoxDecoration(color: sensorColor, shape: BoxShape.circle)),
              const SizedBox(width: 8),
              Text(
                '传感器 ${sensorId.toString().padLeft(2, '0')} - 角度 (${dataList.length}条)',
                style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: sensorColor),
              ),
            ],
          ),
          const SizedBox(height: 12),
          SizedBox(
            height: 180,
            child: LineChart(
              LineChartData(
                gridData: FlGridData(show: true, drawVerticalLine: true, horizontalInterval: 30, verticalInterval: 10,
                  getDrawingHorizontalLine: (value) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1),
                  getDrawingVerticalLine: (value) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1),
                ),
                titlesData: FlTitlesData(
                  show: true,
                  rightTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
                  topTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
                  bottomTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, reservedSize: 30, interval: 10,
                    getTitlesWidget: (value, meta) => SideTitleWidget(axisSide: meta.axisSide, child: Text(value.toInt().toString(), style: const TextStyle(fontSize: 10))),
                  )),
                  leftTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, interval: 30, reservedSize: 40,
                    getTitlesWidget: (value, meta) => SideTitleWidget(axisSide: meta.axisSide, child: Text('${value.toInt()}°', style: const TextStyle(fontSize: 10))),
                  )),
                ),
                borderData: FlBorderData(show: true, border: Border.all(color: Colors.grey.withOpacity(0.3))),
                minX: 0, maxX: (recentData.length - 1).toDouble(), minY: -180, maxY: 180,
                lineBarsData: [
                  LineChartBarData(spots: pitchSpots, isCurved: true, color: Colors.red, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                  LineChartBarData(spots: rollSpots, isCurved: true, color: Colors.green, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                  LineChartBarData(spots: yawSpots, isCurved: true, color: Colors.blue, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
                ],
              ),
            ),
          ),
          const SizedBox(height: 8),
          _buildSensorLegend(sensorId, dataList.isNotEmpty ? dataList.last : null),
        ],
      ),
    );
  }

  Color _getSensorColor(int sensorId) {
    List<Color> colors = [Colors.purple, Colors.orange, Colors.teal, Colors.pink, Colors.indigo, Colors.brown, Colors.cyan, Colors.lime];
    return colors[(sensorId - 1) % colors.length];
  }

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
          if (_isRecording || _isRecordingPaused) ...[
            Container(
              padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
              decoration: BoxDecoration(
                color: _isRecording ? Colors.red.withOpacity(0.1) : Colors.amber.withOpacity(0.1),
                borderRadius: BorderRadius.circular(20),
                border: Border.all(color: _isRecording ? Colors.red : Colors.amber, width: 1),
              ),
              child: Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  Icon(_isRecording ? Icons.fiber_manual_record : Icons.pause_circle, color: _isRecording ? Colors.red : Colors.amber, size: 16),
                  const SizedBox(width: 6),
                  Text(
                    _isRecording ? '正在录制 (${sessionData.length}条数据)' : '录制已暂停 (${sessionData.length}条数据)',
                    style: TextStyle(color: _isRecording ? Colors.red : Colors.amber[800], fontWeight: FontWeight.bold, fontSize: 12),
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
                    style: TextStyle(fontSize: 10, fontWeight: FontWeight.bold, color: _currentActivityType != null ? Colors.blue : Colors.grey),
                  ),
                ],
              ),
            ),
            const SizedBox(height: 16),
          ],
          Row(
            children: [
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: !_isDeviceStarted ? _startDevice : null,
                  icon: const Icon(Icons.power_settings_new, size: 18),
                  label: const Text('启动设备'),
                  style: ElevatedButton.styleFrom(backgroundColor: Colors.green, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: _isDeviceStarted ? _stopDevice : null,
                  icon: const Icon(Icons.stop, size: 18),
                  label: const Text('停止设备'),
                  style: ElevatedButton.styleFrom(backgroundColor: Colors.red, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)),
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          Row(
            children: [
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: _canStartRecording && !_isRecording && !_isRecordingPaused ? _startRecording : (_isRecording ? _pauseRecording : null),
                  icon: Icon(_isRecording ? Icons.pause : Icons.fiber_manual_record, size: 18),
                  label: Text(_isRecording ? '暂停录制' : '开始录制'),
                  style: ElevatedButton.styleFrom(backgroundColor: _isRecording ? Colors.amber : Colors.orange, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: ElevatedButton.icon(
                  onPressed: _canStopRecording ? _stopRecording : null,
                  icon: const Icon(Icons.stop_circle, size: 18),
                  label: const Text('停止录制'),
                  style: ElevatedButton.styleFrom(backgroundColor: Colors.purple, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)),
                ),
              ),
            ],
          ),
          const SizedBox(height: 12),
          SizedBox(
            width: double.infinity,
            child: ElevatedButton.icon(
              onPressed: _isDeviceStarted && !_isCalibrating
                  ? _performCalibration
                  : null,
              icon: const Icon(Icons.tune, size: 18),
              label: Text(_isCalibrating
                  ? '校准中...'
                  : _isCalibrated
                      ? '重新校准'
                      : '校准'),
              style: ElevatedButton.styleFrom(
                backgroundColor: _isCalibrated ? Colors.teal : Colors.orange,
                foregroundColor: Colors.white,
                padding: const EdgeInsets.symmetric(vertical: 12),
              ),
            ),
          ),
          const SizedBox(height: 12),
          SizedBox(
            width: double.infinity,
            child: ElevatedButton.icon(
              onPressed: _canResumeRecording ? _resumeRecording : null,
              icon: const Icon(Icons.play_circle, size: 18),
              label: const Text('恢复录制'),
              style: ElevatedButton.styleFrom(backgroundColor: Colors.blue, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)),
            ),
          ),
        ],
      ),
    );
  }

  Widget _buildSensorLegend(int sensorId, IMUDataPacket? latestData) {
    if (latestData == null) return const SizedBox.shrink();
    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceAround,
      children: [
        _buildLegendItem('俯仰角', '${latestData.anglePitch.toStringAsFixed(1)}°', Colors.red),
        _buildLegendItem('横滚角', '${latestData.angleRoll.toStringAsFixed(1)}°', Colors.green),
        _buildLegendItem('偏航角', '${latestData.angleYaw.toStringAsFixed(1)}°', Colors.blue),
      ],
    );
  }

  Widget _buildChartLegend() {
    if (sensorDataMap.isEmpty) return const SizedBox.shrink();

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
                Container(width: 12, height: 12, decoration: BoxDecoration(color: sensorColor, shape: BoxShape.circle)),
                const SizedBox(width: 8),
                Text(
                  '传感器 ${sensorId.toString().padLeft(2, '0')}: ${dataList.length}条数据',
                  style: TextStyle(fontSize: 12, color: sensorColor, fontWeight: FontWeight.w500),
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
          const Text('多传感器数据概览', style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold)),
          const SizedBox(height: 8),
          ...legendItems,
          const SizedBox(height: 8),
          Text('总数据点数量: $totalDataPoints', style: const TextStyle(fontSize: 12, color: Colors.grey)),
        ],
      ),
    );
  }

  Widget _buildLegendItem(String label, String value, Color color) {
    return Column(
      children: [
        Row(mainAxisSize: MainAxisSize.min, children: [Container(width: 12, height: 2, color: color), const SizedBox(width: 4), Text(label, style: const TextStyle(fontSize: 12))]),
        const SizedBox(height: 2),
        Text(value, style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: color)),
      ],
    );
  }

  void _showToast(String message) {
    if (mounted) {
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text(message), duration: const Duration(seconds: 1)),
      );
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
          Container(
            width: 40, height: 4, margin: const EdgeInsets.symmetric(vertical: 8),
            decoration: BoxDecoration(color: Colors.grey[300], borderRadius: BorderRadius.circular(2)),
          ),

          Padding(
            padding: const EdgeInsets.all(16.0),
            child: TextField(
              controller: _inputController,
              decoration: const InputDecoration(border: OutlineInputBorder(), labelText: "输入要发送的数据", hintText: "请输入数据"),
            ),
          ),

          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 16.0),
            child: Row(
              mainAxisAlignment: MainAxisAlignment.spaceEvenly,
              children: [
                ElevatedButton(onPressed: _toggleDiscovery, child: Text(isScanning ? "停止搜索" : "开始搜索")),
                ElevatedButton(onPressed: isConnected ? _sendData : null, child: const Text("发送数据")),
                ElevatedButton(onPressed: isConnected ? _disconnectDevice : null, child: const Text("断开连接")),
              ],
            ),
          ),

          const SizedBox(height: 16),

          Expanded(
            child: SingleChildScrollView(
              child: Column(
                children: [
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
                            suffixIcon: value.text.isNotEmpty ? IconButton(icon: const Icon(Icons.clear, size: 20), onPressed: _clearSearch) : null,
                            border: OutlineInputBorder(borderRadius: BorderRadius.circular(8), borderSide: BorderSide(color: Colors.grey.shade300)),
                            focusedBorder: OutlineInputBorder(borderRadius: BorderRadius.circular(8), borderSide: const BorderSide(color: Colors.blue)),
                            contentPadding: const EdgeInsets.symmetric(horizontal: 16, vertical: 12),
                          ),
                        );
                      },
                    ),
                  ),

                  const SizedBox(height: 12),

                  Container(
                    height: isConnected ? 120 : 200,
                    margin: const EdgeInsets.symmetric(horizontal: 16),
                    decoration: BoxDecoration(border: Border.all(color: Colors.grey), borderRadius: BorderRadius.circular(8)),
                    child: Column(
                      children: [
                        Container(
                          padding: const EdgeInsets.all(8),
                          decoration: BoxDecoration(color: Colors.grey[100], borderRadius: const BorderRadius.vertical(top: Radius.circular(8))),
                          child: Row(
                            children: [
                              const Icon(Icons.bluetooth, size: 16),
                              const SizedBox(width: 8),
                              Text('蓝牙设备列表 (${filteredDeviceList.length}/${deviceList.length})', style: const TextStyle(fontWeight: FontWeight.bold)),
                            ],
                          ),
                        ),
                        Expanded(
                          child: filteredDeviceList.isEmpty
                              ? Center(child: Text(deviceList.isEmpty ? '暂无设备\n点击"开始搜索"查找设备' : '未找到匹配的设备\n请尝试其他关键字', textAlign: TextAlign.center, style: const TextStyle(color: Colors.grey)))
                              : ListView.builder(
                                  itemCount: filteredDeviceList.length,
                                  itemBuilder: (context, index) {
                                    BluetoothDevice device = filteredDeviceList[index];
                                    return ListTile(
                                      dense: true,
                                      title: Text(device.platformName.isNotEmpty ? device.platformName : "未知设备", style: const TextStyle(fontSize: 14)),
                                      subtitle: Text(device.remoteId.toString(), style: const TextStyle(fontSize: 12)),
                                      onTap: () => _connectToDevice(device),
                                      trailing: connectedDevice == device ? const Icon(Icons.check_circle, color: Colors.green, size: 20) : const Icon(Icons.bluetooth_disabled, size: 16, color: Colors.grey),
                                    );
                                  },
                                ),
                        ),
                      ],
                    ),
                  ),

                  const SizedBox(height: 16),

                  Row(
                    children: [
                      Expanded(
                        child: Container(
                          height: 120, margin: const EdgeInsets.only(left: 16, right: 8), padding: const EdgeInsets.all(8),
                          decoration: BoxDecoration(border: Border.all(color: Colors.grey), borderRadius: BorderRadius.circular(8)),
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Row(children: [const Icon(Icons.send, size: 14, color: Colors.blue), const SizedBox(width: 4), const Text('发送数据', style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold))]),
                              const Divider(height: 8),
                              Expanded(child: SingleChildScrollView(child: Text(sendData, style: const TextStyle(fontSize: 10)))),
                            ],
                          ),
                        ),
                      ),
                      Expanded(
                        child: Container(
                          height: 120, margin: const EdgeInsets.only(left: 8, right: 16), padding: const EdgeInsets.all(8),
                          decoration: BoxDecoration(border: Border.all(color: Colors.grey), borderRadius: BorderRadius.circular(8)),
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Row(children: [const Icon(Icons.download, size: 14, color: Colors.green), const SizedBox(width: 4), const Text('接收数据', style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold))]),
                              const Divider(height: 8),
                              Expanded(child: SingleChildScrollView(child: Text(receiveData, style: const TextStyle(fontSize: 10)))),
                            ],
                          ),
                        ),
                      ),
                    ],
                  ),

                  const SizedBox(height: 16),

                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 16.0),
                    child: SizedBox(
                      width: double.infinity,
                      child: ElevatedButton.icon(
                        onPressed: _clearLog,
                        icon: const Icon(Icons.clear_all, size: 16),
                        label: const Text("清除日志"),
                        style: ElevatedButton.styleFrom(padding: const EdgeInsets.symmetric(vertical: 8)),
                      ),
                    ),
                  ),

                  if (isConnected) ...[
                    const SizedBox(height: 16),
                    const Divider(thickness: 1, indent: 16, endIndent: 16),
                    _buildCommandStatusPanel(),
                    const SizedBox(height: 12),
                    Container(
                      padding: const EdgeInsets.all(16),
                      child: Row(
                        mainAxisAlignment: MainAxisAlignment.center,
                        children: [
                          const Icon(Icons.control_camera, color: Colors.blue),
                          const SizedBox(width: 8),
                          const Text('设备控制', style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold, color: Colors.blue)),
                        ],
                      ),
                    ),
                    _buildControlButtons(),
                    const SizedBox(height: 20),
                  ],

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
                          const Text('实时角度数据', style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold, color: Colors.blue)),
                        ],
                      ),
                    ),
                    _buildChartToggleButtons(),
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
