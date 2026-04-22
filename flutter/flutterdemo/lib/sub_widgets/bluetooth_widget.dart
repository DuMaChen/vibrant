import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:fl_chart/fl_chart.dart';
import 'package:path_provider/path_provider.dart';
import 'dart:io';
import 'dart:async';
import 'dart:convert';
import '../models/ble_segment.dart';
import '../models/chart_data_points.dart';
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

  Map<int, List<IMUDataFrame>> _rawFramesMap = {};
  Map<int, IMUDataFrame> _latestFrameByNode = {};
  Map<int, List<QuatDataPoint>> _quatPointsByNode = {};
  Map<int, List<AccelRawDataPoint>> _accelPointsByNode = {};
  Map<int, List<GyroRawDataPoint>> _gyroPointsByNode = {};
  Timer? _predictionTimer;
  int _requiredSensorCount = 2;
  DateTime? connectionStartTime;
  String? currentDeviceId;
  StreamSubscription<List<ScanResult>>? _scanSubscription;
  static const int maxDataPoints = 50;
  Timer? _chartUpdateTimer;
  bool showAccelChart = true;
  bool showQuatChart = false;
  bool showGyroChart = false;
  bool _isRecording = false;
  bool _isDeviceStarted = false;
  bool _isRecordingPaused = false;
  bool _canStartRecording = false;
  bool _canStopRecording = false;
  bool _canResumeRecording = false;
  bool _isCalibrating = false;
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
    _predictionTimer?.cancel();
    super.dispose();
  }

  void _filterDevices() {
    String s = _searchController.text.toLowerCase();
    setState(() {
      filteredDeviceList = s.isEmpty
          ? List.from(deviceList)
          : deviceList.where((d) => d.platformName.toLowerCase().contains(s) || d.remoteId.toString().toLowerCase().contains(s)).toList();
    });
  }

  void _clearSearch() => _searchController.clear();

  Future<void> _initializeModel() async {
    try { _modelManager = ModelManager(); await _modelManager!.initialize(); }
    catch (e) { debugPrint('模型管理器初始化失败: $e'); }
  }

  Future<bool> _checkPermissions() async {
    try {
      if (!await FlutterBluePlus.isOn) { _showToast("请先开启蓝牙"); return false; }
      Map<Permission, PermissionStatus> statuses = await [
        Permission.bluetoothScan, Permission.bluetoothConnect, Permission.bluetoothAdvertise, Permission.location,
      ].request();
      List<String> denied = [];
      statuses.forEach((p, s) { if (s != PermissionStatus.granted) denied.add(p.toString().split('.').last); });
      if (denied.isNotEmpty) { _showToast("缺少权限: ${denied.join(', ')}"); return false; }
      return true;
    } catch (e) { debugPrint('权限检查失败: $e'); return false; }
  }

  Future<void> _toggleDiscovery() async {
    if (isScanning) {
      try { await FlutterBluePlus.stopScan(); await _scanSubscription?.cancel(); setState(() => isScanning = false); _showToast("搜索设备结束!"); }
      catch (e) { debugPrint('停止扫描失败: $e'); }
    } else {
      if (!await _checkPermissions()) return;
      try {
        setState(() { deviceList.clear(); filteredDeviceList.clear(); isScanning = true; });
        _showToast("搜索设备开始...");
        await FlutterBluePlus.startScan(timeout: const Duration(seconds: 10));
        _scanSubscription = FlutterBluePlus.scanResults.listen((results) {
          for (ScanResult r in results) {
            if (!deviceList.contains(r.device) && r.device.platformName.isNotEmpty) {
              setState(() => deviceList.add(r.device));
              _filterDevices();
            }
          }
        }, onError: (e) { debugPrint('扫描错误: $e'); setState(() => isScanning = false); });
        Future.delayed(const Duration(seconds: 10), () { if (mounted && isScanning) { setState(() => isScanning = false); _showToast("搜索设备结束!"); } });
      } catch (e) { debugPrint('开始扫描失败: $e'); setState(() => isScanning = false); }
    }
  }

  Future<void> _connectToDevice(BluetoothDevice device) async {
    try {
      _bleManager.onImuData = _onImuDataReceived;
      _bleManager.onHealthStatus = (h) => setState(() { _lastHealthData = h; _activeNodeCount = h.activeNodes; _updateStateFromEsp32(h.sysState); });
      _bleManager.onCommandResultChanged = (r) => setState(() => _lastCommandResult = r);
      _bleManager.onDisconnected = () => setState(() {
        isConnected = false; connectedDevice = null; _isDeviceStarted = false;
        _isRecording = false; _isRecordingPaused = false;
        _canStartRecording = false; _canStopRecording = false; _canResumeRecording = false;
      });
      _bleManager.onCommLog = (log) {
        if (!mounted) return;
        setState(() {
          if (log.startsWith('→')) { sendData = sendData == "显示发送的数据" || sendData.length > 2000 ? log : '$sendData\n$log'; }
          else { receiveData = receiveData == "显示接收的数据" || receiveData.length > 2000 ? log : '$receiveData\n$log'; }
        });
      };
      await _bleManager.connect(device);
      setState(() { connectedDevice = device; isConnected = true; connectionStartTime = DateTime.now(); currentDeviceId = device.remoteId.toString(); });
      _showToast("连接成功，MTU: ${_bleManager.negotiatedMtu ?? '默认'}");
    } catch (e) { debugPrint('连接失败: $e'); _showToast("连接失败: $e"); }
  }

  Future<void> _disconnectDevice() async {
    await _saveSessionData();
    await _bleManager.disconnect();
    setState(() {
      connectedDevice = null; isConnected = false; _isDeviceStarted = false;
      _isRecording = false; _isRecordingPaused = false;
      _canStartRecording = false; _canStopRecording = false; _canResumeRecording = false;
      _activeNodeCount = 0; _lastHealthData = null; _lastCommandResult = null;
    });
    _showToast("设备已断开连接，数据已保存");
  }

  void _onImuDataReceived(BleDataStreamPacket packet) {
    for (final frame in packet.frames) {
      if (frame.isCalibrationFrame) continue;
      if (_isRecording) {
        _rawFramesMap.putIfAbsent(frame.nodeId, () => []);
        _rawFramesMap[frame.nodeId]!.add(frame);
        if (_rawFramesMap[frame.nodeId]!.length > 10000) {
          _rawFramesMap[frame.nodeId] = _rawFramesMap[frame.nodeId]!.sublist(_rawFramesMap[frame.nodeId]!.length - 8000);
        }
      }
      _processFrame(frame);
    }
  }

  void _processFrame(IMUDataFrame frame) {
    setState(() {
      _latestFrameByNode[frame.nodeId] = frame;
      _quatPointsByNode.putIfAbsent(frame.nodeId, () => []);
      _quatPointsByNode[frame.nodeId]!.add(QuatDataPoint.fromIMUDataFrame(frame));
      if (_quatPointsByNode[frame.nodeId]!.length > maxDataPoints) _quatPointsByNode[frame.nodeId] = _quatPointsByNode[frame.nodeId]!.sublist(_quatPointsByNode[frame.nodeId]!.length - maxDataPoints);
      _accelPointsByNode.putIfAbsent(frame.nodeId, () => []);
      _accelPointsByNode[frame.nodeId]!.add(AccelRawDataPoint.fromIMUDataFrame(frame));
      if (_accelPointsByNode[frame.nodeId]!.length > maxDataPoints) _accelPointsByNode[frame.nodeId] = _accelPointsByNode[frame.nodeId]!.sublist(_accelPointsByNode[frame.nodeId]!.length - maxDataPoints);
      _gyroPointsByNode.putIfAbsent(frame.nodeId, () => []);
      _gyroPointsByNode[frame.nodeId]!.add(GyroRawDataPoint.fromIMUDataFrame(frame));
      if (_gyroPointsByNode[frame.nodeId]!.length > maxDataPoints) _gyroPointsByNode[frame.nodeId] = _gyroPointsByNode[frame.nodeId]!.sublist(_gyroPointsByNode[frame.nodeId]!.length - maxDataPoints);
      _predictionTimer?.cancel();
      _predictionTimer = Timer(const Duration(milliseconds: 50), () {
        if (_latestFrameByNode.length >= _requiredSensorCount) _performPredictionWithAllSensors().catchError((e) => debugPrint('预测错误: $e'));
      });
    });
    _throttleChartUpdate();
  }

  Future<void> _performPredictionWithAllSensors() async {
    if (_latestFrameByNode.isEmpty || _latestFrameByNode.length != 2) return;
    Map<String, dynamic>? finalPrediction;
    for (int nodeId in (_latestFrameByNode.keys.toList()..sort())) {
      final features = _extract6AxisFeatures(_latestFrameByNode[nodeId]!);
      final result = await _predictWithModel(features);
      if (result != null) finalPrediction = result;
    }
    if (finalPrediction != null) _updatePredictionUI(finalPrediction['predicted_class'], finalPrediction['max_probability']);
  }

  List<double> _extract6AxisFeatures(IMUDataFrame f) => [f.gyro[0], f.gyro[1], f.gyro[2], f.accel[0], f.accel[1], f.accel[2]];

  Future<Map<String, dynamic>?> _predictWithModel(List<double> input) async {
    if (_modelManager == null || !_modelManager!.isModelLoaded) return null;
    return await _modelManager!.predict(input);
  }

  void _updatePredictionUI(String cls, double prob) {
    if (_currentActivityType != cls || (prob > 0.5 && (_currentActivityProb == null || (prob - _currentActivityProb!).abs() > 0.1))) {
      setState(() { _currentActivityType = cls; _currentActivityProb = prob; });
    }
  }

  void _updateStateFromEsp32(int sysState) {
    switch (sysState) {
      case SysState.ESP32_STATE_NOT_INITIALIZED:
      case SysState.ESP32_STATE_CONNECTED_WITHOUT_INITIALIZED:
        _isDeviceStarted = false; _isRecording = false; _isRecordingPaused = false;
        _canStartRecording = false; _canStopRecording = false; _canResumeRecording = false; break;
      case SysState.ESP32_STATE_BEACONING:
        _isDeviceStarted = true; _isRecording = false; _isRecordingPaused = false;
        _canStartRecording = true; _canStopRecording = false; _canResumeRecording = false; break;
      case SysState.ESP32_STATE_RECORDING:
        _isDeviceStarted = true; _isRecording = true; _isRecordingPaused = false;
        _canStartRecording = false; _canStopRecording = true; _canResumeRecording = false; break;
      case SysState.ESP32_STATE_PAUSED:
        _isDeviceStarted = true; _isRecording = false; _isRecordingPaused = true;
        _canStartRecording = false; _canStopRecording = true; _canResumeRecording = true; break;
      case SysState.ESP32_STATE_DISCONNECTED:
      case SysState.ESP32_STATE_ERROR:
        _isDeviceStarted = false; _isRecording = false; _isRecordingPaused = false;
        _canStartRecording = false; _canStopRecording = false; _canResumeRecording = false; break;
    }
  }

  void _throttleChartUpdate() {
    _chartUpdateTimer?.cancel();
    _chartUpdateTimer = Timer(const Duration(milliseconds: 100), () { if (mounted) setState(() {}); });
  }

  Future<void> _startDevice() async {
    final ok = await _bleManager.resetDevice();
    setState(() { _isDeviceStarted = true; _canStartRecording = true; _canStopRecording = false; _canResumeRecording = false; });
    _showToast(ok ? "设备已启动（复位+节点发现）" : "复位指令已发送，等待节点发现完成");
  }

  Future<void> _stopDevice() async {
    final ok = await _bleManager.emergencyStop();
    if (ok) { setState(() { _isDeviceStarted = false; _isRecording = false; _isRecordingPaused = false; _canStartRecording = false; _canStopRecording = false; _canResumeRecording = false; }); _showToast("设备已停止"); }
    else _showToast("设备停止失败");
  }

  Future<void> _startRecording() async {
    final confirmed = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
      title: const Text('校准并开始录制'),
      content: const Text('请保持"双手自然下垂，掌心贴大腿"的标准姿势。\n系统将先校准传感器，然后自动开始录制。'),
      actions: [TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('取消')), ElevatedButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('开始'))],
    ));
    if (confirmed != true) return;
    setState(() => _isCalibrating = true);
    final result = await _bleManager.calibrateAndStart();
    setState(() { _isCalibrating = false; });
    if (result.success) {
      setState(() { _isRecording = true; _isRecordingPaused = false; _canStartRecording = false; _canStopRecording = true; _canResumeRecording = false; });
      _showToast('校准成功，已开始录制');
    } else {
      _showToast('校准失败，请重试');
    }
  }

  Future<void> _pauseRecording() async {
    final ok = await _bleManager.pauseRecording();
    if (ok) { setState(() { _isRecording = false; _isRecordingPaused = true; _canStartRecording = false; _canStopRecording = true; _canResumeRecording = true; }); _showToast("录制已暂停"); }
    else _showToast("暂停录制失败");
  }

  Future<void> _stopRecording() async {
    final ok = await _bleManager.stopRecording();
    if (ok) { await _saveRecordingData(); setState(() { _isRecording = false; _isRecordingPaused = false; _canStartRecording = true; _canStopRecording = false; _canResumeRecording = false; _rawFramesMap.clear(); }); _showToast("录制已停止，数据已保存"); }
    else _showToast("停止录制失败");
  }

  Future<void> _resumeRecording() async {
    final confirmed = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
      title: const Text('校准并恢复录制'),
      content: const Text('建议重新校准后再恢复录制。\n请保持标准姿势，系统将先校准再恢复。'),
      actions: [TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('取消')), ElevatedButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('恢复'))],
    ));
    if (confirmed != true) return;
    setState(() => _isCalibrating = true);
    final result = await _bleManager.calibrateAndResume();
    setState(() { _isCalibrating = false; });
    if (result.success) {
      setState(() { _isRecording = true; _isRecordingPaused = false; _canStartRecording = false; _canStopRecording = true; _canResumeRecording = false; });
      _showToast('校准成功，已恢复录制');
    } else {
      _showToast('校准失败，请重试');
    }
  }

  void _sendData() { if (!isConnected) return; final t = _inputController.text.trim(); if (t.isEmpty) return; setState(() { sendData = sendData == "显示发送的数据" ? "发送: $t" : "$sendData\n发送: $t"; }); _inputController.clear(); }
  void _clearLog() => setState(() { sendData = "显示发送的数据"; receiveData = "显示接收的数据"; });

  Future<void> _saveRecordingData() async {
    if (_rawFramesMap.isEmpty) { _showToast('没有录制数据需要保存'); return; }
    try {
      String ts = DateTime.now().millisecondsSinceEpoch.toString();
      String devId = currentDeviceId?.replaceAll(':', '').replaceAll('-', '') ?? 'unknown';
      String baseName = '${ts}_${devId}_multisensor_recording';
      Directory appDocDir;
      try { appDocDir = await getApplicationDocumentsDirectory(); } catch (_) { appDocDir = await getApplicationSupportDirectory(); }
      Directory dataDir = Directory('${appDocDir.path}/multisensor_recordings');
      if (!await dataDir.exists()) await dataDir.create(recursive: true);
      int total = 0; _rawFramesMap.forEach((_, l) => total += l.length);
      await _saveAsCSV(dataDir, baseName, total);
      await _saveAsJSON(dataDir, baseName, total);
      if (mounted) _showToast('多传感器数据已保存: $total条记录');
      await _uploadRecordedData('${dataDir.path}/$baseName.csv', total);
    } catch (e) { debugPrint('保存录制数据失败: $e'); }
  }

  Future<void> _uploadRecordedData(String path, int total) async {
    try {
      final token = await ApiService.getToken(); if (token == null) return;
      UploadManager().startUpload(path, fields: {'description': '蓝牙录制数据 - $total 条记录'},
        onProgress: (_) {}, onComplete: (_) { if (mounted) _showToast('数据已上传到服务器'); }, onError: (e) => debugPrint('上传失败: $e'));
    } catch (e) { debugPrint('上传准备失败: $e'); }
  }

  Future<void> _saveAsCSV(Directory dir, String baseName, int total) async {
    File f = File('${dir.path}/$baseName.csv');
    StringBuffer buf = StringBuffer();
    buf.writeln('# 多传感器IMU录制数据文件 (CSV格式)');
    buf.writeln('# 录制时间: ${DateTime.now().toIso8601String()}');
    buf.writeln('# 设备ID: $currentDeviceId');
    buf.writeln('# 传感器数量: ${_rawFramesMap.length}');
    buf.writeln('# 总数据点数量: $total');
    buf.writeln(IMUDataFrame.csvHeader());
    final calibration = _bleManager.calibrationData;
    if (calibration != null) {
      for (final entry in calibration.referenceFrames.entries) {
        final ref = entry.value;
        final calibFrame = IMUDataFrame(
          nodeId: ref.nodeId, seqNum: IMUDataFrame.calibSeqSuccess,
          accel: [0, 0, 0], gyro: [0, 0, 0], linearAcc: [0, 0, 0],
          quat: ref.quat, localTimeDelta: 0,
        );
        buf.writeln(calibFrame.toCsvString());
      }
    }
    for (int nodeId in (_rawFramesMap.keys.toList()..sort())) {
      for (IMUDataFrame frame in _rawFramesMap[nodeId]!) buf.writeln(frame.toCsvString());
    }
    await f.writeAsString(buf.toString());
  }

  Future<void> _saveAsJSON(Directory dir, String baseName, int total) async {
    File f = File('${dir.path}/$baseName.json');
    Map<String, dynamic> json = {
      'metadata': { 'recordingTime': DateTime.now().toIso8601String(), 'deviceId': currentDeviceId, 'sensorCount': _rawFramesMap.length, 'totalDataPoints': total },
      'sensors': <String, dynamic>{},
    };
    _rawFramesMap.forEach((nodeId, frameList) {
      json['sensors']['sensor_${nodeId.toString().padLeft(2, '0')}'] = {
        'sensorId': nodeId, 'dataCount': frameList.length,
        'data': frameList.map((fr) => {
          'seqNum': fr.seqNum,
          'accel': {'x': fr.accel[0], 'y': fr.accel[1], 'z': fr.accel[2]},
          'gyro': {'x': fr.gyro[0], 'y': fr.gyro[1], 'z': fr.gyro[2]},
          'linearAcc': {'x': fr.linearAcc[0], 'y': fr.linearAcc[1], 'z': fr.linearAcc[2]},
          'quat': {'w': fr.quat.w, 'x': fr.quat.x, 'y': fr.quat.y, 'z': fr.quat.z},
          'localTimeDelta': fr.localTimeDelta,
        }).toList(),
      };
    });
    await f.writeAsString(const JsonEncoder.withIndent('  ').convert(json));
  }

  Future<void> _saveSessionData() async {
    if (_rawFramesMap.isEmpty || connectionStartTime == null || currentDeviceId == null) return;
    try {
      String ts = connectionStartTime!.millisecondsSinceEpoch.toString();
      String devId = currentDeviceId!.replaceAll(':', '').replaceAll('-', '');
      Directory appDocDir;
      try { appDocDir = await getApplicationDocumentsDirectory(); } catch (_) { appDocDir = await getApplicationSupportDirectory(); }
      Directory dataDir = Directory('${appDocDir.path}/multisensor_recordings');
      if (!await dataDir.exists()) await dataDir.create(recursive: true);
      File f = File('${dataDir.path}/${ts}_${devId}_session.csv');
      StringBuffer buf = StringBuffer();
      buf.writeln('# IMU会话数据');
      buf.writeln('# 连接时间: ${connectionStartTime!.toIso8601String()}');
      buf.writeln('# 设备ID: $currentDeviceId');
      buf.writeln(IMUDataFrame.csvHeader());
      for (int nodeId in (_rawFramesMap.keys.toList()..sort())) {
        for (IMUDataFrame frame in _rawFramesMap[nodeId]!) buf.writeln(frame.toCsvString());
      }
      await f.writeAsString(buf.toString());
    } catch (e) { debugPrint('保存会话数据失败: $e'); }
  }

  // ==================== UI ====================

  Widget _buildCommandStatusPanel() {
    return Container(
      margin: const EdgeInsets.symmetric(horizontal: 16), padding: const EdgeInsets.all(12),
      decoration: BoxDecoration(color: Colors.grey[50], border: Border.all(color: Colors.grey.withOpacity(0.3)), borderRadius: BorderRadius.circular(8)),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [const Icon(Icons.terminal, size: 16, color: Colors.blue), const SizedBox(width: 6), const Text('通信状态', style: TextStyle(fontSize: 13, fontWeight: FontWeight.bold, color: Colors.blue))]),
        const SizedBox(height: 8),
        Row(children: [
          Expanded(child: _buildStatusItem('上次指令', _lastCommandResult?.cmdTypeName ?? '--', _getCommandStatusColor())),
          const SizedBox(width: 8),
          Expanded(child: _buildStatusItem('执行结果', _lastCommandResult?.statusText ?? '--', _getCommandStatusColor())),
          const SizedBox(width: 8),
          Expanded(child: _buildStatusItem('响应节点', '$_activeNodeCount', _activeNodeCount > 0 ? Colors.green : Colors.grey)),
        ]),
        if (_lastHealthData != null) ...[
          const SizedBox(height: 6),
          Row(children: [
            Expanded(child: _buildStatusItem('设备状态', _lastHealthData!.sysStateText, _getSysStateColor(_lastHealthData!.sysState))),
            const SizedBox(width: 8),
            Expanded(child: _buildStatusItem('MTU', '${_bleManager.negotiatedMtu ?? "--"}', Colors.grey)),
            const SizedBox(width: 8), const Expanded(child: SizedBox()),
          ]),
        ],
      ]),
    );
  }

  Widget _buildStatusItem(String label, String value, Color color) => Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
    Text(label, style: const TextStyle(fontSize: 10, color: Colors.grey)), const SizedBox(height: 2),
    Text(value, style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold, color: color), overflow: TextOverflow.ellipsis),
  ]);

  Color _getCommandStatusColor() {
    if (_lastCommandResult == null) return Colors.grey;
    return switch (_lastCommandResult!.status) {
      CommandStatus.idle => Colors.grey, CommandStatus.pending => Colors.orange,
      CommandStatus.success => Colors.green, CommandStatus.failed => Colors.red,
      CommandStatus.conflict => Colors.deepOrange, CommandStatus.timeout => Colors.amber,
    };
  }

  Color _getSysStateColor(int s) => switch (s) {
    SysState.ESP32_STATE_BEACONING => Colors.green, SysState.ESP32_STATE_RECORDING => Colors.blue,
    SysState.ESP32_STATE_PAUSED => Colors.orange, SysState.ESP32_STATE_ERROR => Colors.red, _ => Colors.grey,
  };

  Widget _buildChartToggleButtons() => Container(
    margin: const EdgeInsets.symmetric(horizontal: 16),
    child: Row(mainAxisAlignment: MainAxisAlignment.center, children: [
      ChoiceChip(label: const Text('加速度'), selected: showAccelChart, onSelected: (v) => setState(() { showAccelChart = v; showQuatChart = false; showGyroChart = false; })),
      const SizedBox(width: 8),
      ChoiceChip(label: const Text('四元数'), selected: showQuatChart, onSelected: (v) => setState(() { showQuatChart = v; showAccelChart = false; showGyroChart = false; })),
      const SizedBox(width: 8),
      ChoiceChip(label: const Text('陀螺仪'), selected: showGyroChart, onSelected: (v) => setState(() { showGyroChart = v; showAccelChart = false; showQuatChart = false; })),
    ]),
  );

  Widget _buildAccelChart(int nodeId, List<AccelRawDataPoint> points) {
    if (points.isEmpty) return const SizedBox.shrink();
    List<FlSpot> xS = [], yS = [], zS = [];
    for (int i = 0; i < points.length; i++) { xS.add(FlSpot(i.toDouble(), points[i].x)); yS.add(FlSpot(i.toDouble(), points[i].y)); zS.add(FlSpot(i.toDouble(), points[i].z)); }
    Color c = _getSensorColor(nodeId);
    return Container(margin: const EdgeInsets.symmetric(horizontal: 16), padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(border: Border.all(color: c.withOpacity(0.3)), borderRadius: BorderRadius.circular(8), color: c.withOpacity(0.05)),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [Container(width: 12, height: 12, decoration: BoxDecoration(color: c, shape: BoxShape.circle)), const SizedBox(width: 8),
          Text('节点 $nodeId - 加速度 (g) (${points.length}条)', style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: c))]),
        const SizedBox(height: 12),
        SizedBox(height: 180, child: LineChart(LineChartData(
          gridData: FlGridData(show: true, drawVerticalLine: true, getDrawingHorizontalLine: (v) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1), getDrawingVerticalLine: (v) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1)),
          titlesData: FlTitlesData(show: true, rightTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)), topTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
            bottomTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, reservedSize: 30, interval: 10, getTitlesWidget: (v, m) => SideTitleWidget(axisSide: m.axisSide, child: Text(v.toInt().toString(), style: const TextStyle(fontSize: 10))))),
            leftTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, interval: 1, reservedSize: 40, getTitlesWidget: (v, m) => SideTitleWidget(axisSide: m.axisSide, child: Text('${v.toStringAsFixed(1)}g', style: const TextStyle(fontSize: 9)))))),
          borderData: FlBorderData(show: true, border: Border.all(color: Colors.grey.withOpacity(0.3))),
          minX: 0, maxX: (points.length - 1).toDouble(), minY: -4, maxY: 4,
          lineBarsData: [
            LineChartBarData(spots: xS, isCurved: true, color: Colors.red, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: yS, isCurved: true, color: Colors.green, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: zS, isCurved: true, color: Colors.blue, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
          ],
        ))),
        const SizedBox(height: 8),
        if (_latestFrameByNode.containsKey(nodeId)) Row(mainAxisAlignment: MainAxisAlignment.spaceAround, children: [
          _buildLegendItem('X', '${(_latestFrameByNode[nodeId]!.accel[0] / 1000.0).toStringAsFixed(2)} g', Colors.red),
          _buildLegendItem('Y', '${(_latestFrameByNode[nodeId]!.accel[1] / 1000.0).toStringAsFixed(2)} g', Colors.green),
          _buildLegendItem('Z', '${(_latestFrameByNode[nodeId]!.accel[2] / 1000.0).toStringAsFixed(2)} g', Colors.blue),
        ]),
      ]));
  }

  Widget _buildQuatChart(int nodeId, List<QuatDataPoint> points) {
    if (points.isEmpty) return const SizedBox.shrink();
    List<FlSpot> wS = [], xS = [], yS = [], zS = [];
    for (int i = 0; i < points.length; i++) { wS.add(FlSpot(i.toDouble(), points[i].w)); xS.add(FlSpot(i.toDouble(), points[i].x)); yS.add(FlSpot(i.toDouble(), points[i].y)); zS.add(FlSpot(i.toDouble(), points[i].z)); }
    Color c = _getSensorColor(nodeId);
    return Container(margin: const EdgeInsets.symmetric(horizontal: 16), padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(border: Border.all(color: c.withOpacity(0.3)), borderRadius: BorderRadius.circular(8), color: c.withOpacity(0.05)),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [Container(width: 12, height: 12, decoration: BoxDecoration(color: c, shape: BoxShape.circle)), const SizedBox(width: 8),
          Text('节点 $nodeId - 四元数 (${points.length}条)', style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: c))]),
        const SizedBox(height: 12),
        SizedBox(height: 180, child: LineChart(LineChartData(
          gridData: FlGridData(show: true, drawVerticalLine: true, getDrawingHorizontalLine: (v) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1), getDrawingVerticalLine: (v) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1)),
          titlesData: FlTitlesData(show: true, rightTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)), topTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
            bottomTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, reservedSize: 30, interval: 10, getTitlesWidget: (v, m) => SideTitleWidget(axisSide: m.axisSide, child: Text(v.toInt().toString(), style: const TextStyle(fontSize: 10))))),
            leftTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, interval: 0.5, reservedSize: 40, getTitlesWidget: (v, m) => SideTitleWidget(axisSide: m.axisSide, child: Text(v.toStringAsFixed(1), style: const TextStyle(fontSize: 9)))))),
          borderData: FlBorderData(show: true, border: Border.all(color: Colors.grey.withOpacity(0.3))),
          minX: 0, maxX: (points.length - 1).toDouble(), minY: -1, maxY: 1,
          lineBarsData: [
            LineChartBarData(spots: wS, isCurved: true, color: Colors.purple, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: xS, isCurved: true, color: Colors.red, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: yS, isCurved: true, color: Colors.green, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: zS, isCurved: true, color: Colors.blue, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
          ],
        ))),
        const SizedBox(height: 8),
        if (_latestFrameByNode.containsKey(nodeId)) Row(mainAxisAlignment: MainAxisAlignment.spaceAround, children: [
          _buildLegendItem('W', _latestFrameByNode[nodeId]!.quat.w.toStringAsFixed(3), Colors.purple),
          _buildLegendItem('X', _latestFrameByNode[nodeId]!.quat.x.toStringAsFixed(3), Colors.red),
          _buildLegendItem('Y', _latestFrameByNode[nodeId]!.quat.y.toStringAsFixed(3), Colors.green),
          _buildLegendItem('Z', _latestFrameByNode[nodeId]!.quat.z.toStringAsFixed(3), Colors.blue),
        ]),
      ]));
  }

  Widget _buildGyroChart(int nodeId, List<GyroRawDataPoint> points) {
    if (points.isEmpty) return const SizedBox.shrink();
    List<FlSpot> xS = [], yS = [], zS = [];
    for (int i = 0; i < points.length; i++) { xS.add(FlSpot(i.toDouble(), points[i].x)); yS.add(FlSpot(i.toDouble(), points[i].y)); zS.add(FlSpot(i.toDouble(), points[i].z)); }
    Color c = _getSensorColor(nodeId);
    return Container(margin: const EdgeInsets.symmetric(horizontal: 16), padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(border: Border.all(color: c.withOpacity(0.3)), borderRadius: BorderRadius.circular(8), color: c.withOpacity(0.05)),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [Container(width: 12, height: 12, decoration: BoxDecoration(color: c, shape: BoxShape.circle)), const SizedBox(width: 8),
          Text('节点 $nodeId - 陀螺仪 (°/s) (${points.length}条)', style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: c))]),
        const SizedBox(height: 12),
        SizedBox(height: 180, child: LineChart(LineChartData(
          gridData: FlGridData(show: true, drawVerticalLine: true, getDrawingHorizontalLine: (v) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1), getDrawingVerticalLine: (v) => FlLine(color: Colors.grey.withOpacity(0.3), strokeWidth: 1)),
          titlesData: FlTitlesData(show: true, rightTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)), topTitles: AxisTitles(sideTitles: SideTitles(showTitles: false)),
            bottomTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, reservedSize: 30, interval: 10, getTitlesWidget: (v, m) => SideTitleWidget(axisSide: m.axisSide, child: Text(v.toInt().toString(), style: const TextStyle(fontSize: 10))))),
            leftTitles: AxisTitles(sideTitles: SideTitles(showTitles: true, interval: 200, reservedSize: 48, getTitlesWidget: (v, m) => SideTitleWidget(axisSide: m.axisSide, child: Text('${v.toInt()}°/s', style: const TextStyle(fontSize: 9)))))),
          borderData: FlBorderData(show: true, border: Border.all(color: Colors.grey.withOpacity(0.3))),
          minX: 0, maxX: (points.length - 1).toDouble(), minY: -1000, maxY: 1000,
          lineBarsData: [
            LineChartBarData(spots: xS, isCurved: true, color: Colors.red, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: yS, isCurved: true, color: Colors.green, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
            LineChartBarData(spots: zS, isCurved: true, color: Colors.blue, barWidth: 2, isStrokeCapRound: true, dotData: FlDotData(show: false), belowBarData: BarAreaData(show: false)),
          ],
        ))),
        const SizedBox(height: 8),
        if (_latestFrameByNode.containsKey(nodeId)) Row(mainAxisAlignment: MainAxisAlignment.spaceAround, children: [
          _buildLegendItem('X', '${_latestFrameByNode[nodeId]!.gyro[0].toStringAsFixed(1)} °/s', Colors.red),
          _buildLegendItem('Y', '${_latestFrameByNode[nodeId]!.gyro[1].toStringAsFixed(1)} °/s', Colors.green),
          _buildLegendItem('Z', '${_latestFrameByNode[nodeId]!.gyro[2].toStringAsFixed(1)} °/s', Colors.blue),
        ]),
      ]));
  }

  Widget _buildMultiSensorCharts() {
    if (_latestFrameByNode.isEmpty) return Container(height: 200, child: const Center(child: Text('等待传感器数据...', style: TextStyle(fontSize: 16, color: Colors.grey))));
    List<Widget> charts = [];
    for (int nodeId in (_latestFrameByNode.keys.toList()..sort())) {
      if (showAccelChart && _accelPointsByNode.containsKey(nodeId)) charts.add(_buildAccelChart(nodeId, _accelPointsByNode[nodeId]!));
      else if (showQuatChart && _quatPointsByNode.containsKey(nodeId)) charts.add(_buildQuatChart(nodeId, _quatPointsByNode[nodeId]!));
      else if (showGyroChart && _gyroPointsByNode.containsKey(nodeId)) charts.add(_buildGyroChart(nodeId, _gyroPointsByNode[nodeId]!));
      charts.add(const SizedBox(height: 16));
    }
    return charts.isEmpty ? Container(height: 200, child: const Center(child: Text('等待传感器数据...', style: TextStyle(fontSize: 16, color: Colors.grey)))) : Column(children: charts);
  }

  Color _getSensorColor(int id) => [Colors.purple, Colors.orange, Colors.teal, Colors.pink, Colors.indigo, Colors.brown, Colors.cyan, Colors.lime][(id - 1) % 8];

  Widget _buildControlButtons() => Container(
    margin: const EdgeInsets.symmetric(horizontal: 16), padding: const EdgeInsets.all(16),
    decoration: BoxDecoration(border: Border.all(color: Colors.grey.withOpacity(0.3)), borderRadius: BorderRadius.circular(8), color: Colors.grey[50]),
    child: Column(children: [
      if (_isRecording || _isRecordingPaused) ...[
        Container(padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
          decoration: BoxDecoration(color: _isRecording ? Colors.red.withOpacity(0.1) : Colors.amber.withOpacity(0.1), borderRadius: BorderRadius.circular(20), border: Border.all(color: _isRecording ? Colors.red : Colors.amber, width: 1)),
          child: Row(mainAxisSize: MainAxisSize.min, children: [
            Icon(_isRecording ? Icons.fiber_manual_record : Icons.pause_circle, color: _isRecording ? Colors.red : Colors.amber, size: 16), const SizedBox(width: 6),
            Text(_isRecording ? '正在录制' : '录制已暂停', style: TextStyle(color: _isRecording ? Colors.red : Colors.amber[800], fontWeight: FontWeight.bold, fontSize: 12)),
          ])),
        const SizedBox(height: 12),
        if (_currentActivityType != null) Container(margin: const EdgeInsets.symmetric(horizontal: 16), padding: const EdgeInsets.all(12),
          decoration: BoxDecoration(color: Colors.blue.withOpacity(0.05), border: Border.all(color: Colors.blue.withOpacity(0.3)), borderRadius: BorderRadius.circular(8)),
          child: Row(mainAxisAlignment: MainAxisAlignment.center, children: [
            const Icon(Icons.run_circle, color: Colors.blue, size: 20), const SizedBox(width: 8),
            Text('$_currentActivityType（${(_currentActivityProb! * 100).toStringAsFixed(1)}%）', style: const TextStyle(fontSize: 10, fontWeight: FontWeight.bold, color: Colors.blue)),
          ])),
        const SizedBox(height: 16),
      ],
      Row(children: [
        Expanded(child: ElevatedButton.icon(onPressed: !_isDeviceStarted ? _startDevice : null, icon: const Icon(Icons.power_settings_new, size: 18), label: const Text('启动设备'),
          style: ElevatedButton.styleFrom(backgroundColor: Colors.green, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)))),
        const SizedBox(width: 12),
        Expanded(child: ElevatedButton.icon(onPressed: _isDeviceStarted ? _stopDevice : null, icon: const Icon(Icons.stop, size: 18), label: const Text('停止设备'),
          style: ElevatedButton.styleFrom(backgroundColor: Colors.red, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)))),
      ]),
      const SizedBox(height: 12),
      Row(children: [
        Expanded(child: ElevatedButton.icon(onPressed: _canStartRecording && !_isRecording && !_isRecordingPaused ? _startRecording : (_isRecording ? _pauseRecording : null),
          icon: Icon(_isRecording ? Icons.pause : Icons.fiber_manual_record, size: 18), label: Text(_isRecording ? '暂停录制' : '开始录制'),
          style: ElevatedButton.styleFrom(backgroundColor: _isRecording ? Colors.amber : Colors.orange, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)))),
        const SizedBox(width: 12),
        Expanded(child: ElevatedButton.icon(onPressed: _canStopRecording ? _stopRecording : null, icon: const Icon(Icons.stop_circle, size: 18), label: const Text('停止录制'),
          style: ElevatedButton.styleFrom(backgroundColor: Colors.purple, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)))),
      ]),
      const SizedBox(height: 12),
      SizedBox(width: double.infinity, child: ElevatedButton.icon(onPressed: _canResumeRecording ? _resumeRecording : null,
        icon: const Icon(Icons.play_circle, size: 18), label: const Text('恢复录制'),
        style: ElevatedButton.styleFrom(backgroundColor: Colors.blue, foregroundColor: Colors.white, padding: const EdgeInsets.symmetric(vertical: 12)))),
    ]),
  );

  Widget _buildLegendItem(String label, String value, Color color) => Column(children: [
    Row(mainAxisSize: MainAxisSize.min, children: [Container(width: 12, height: 2, color: color), const SizedBox(width: 4), Text(label, style: const TextStyle(fontSize: 12))]),
    const SizedBox(height: 2), Text(value, style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold, color: color)),
  ]);

  Widget _buildChartLegend() {
    if (_latestFrameByNode.isEmpty) return const SizedBox.shrink();
    List<Widget> items = []; int total = 0;
    _rawFramesMap.forEach((id, l) { total += l.length; if (l.isNotEmpty) items.add(Container(margin: const EdgeInsets.symmetric(vertical: 4), child: Row(children: [Container(width: 12, height: 12, decoration: BoxDecoration(color: _getSensorColor(id), shape: BoxShape.circle)), const SizedBox(width: 8), Text('节点 $id: ${l.length}条', style: TextStyle(fontSize: 12, color: _getSensorColor(id), fontWeight: FontWeight.w500))]))); });
    return Container(padding: const EdgeInsets.all(16), child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      const Text('多传感器数据概览', style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold)), const SizedBox(height: 8), ...items, const SizedBox(height: 8),
      Text('总数据点: $total', style: const TextStyle(fontSize: 12, color: Colors.grey)),
    ]));
  }

  void _showToast(String msg) { if (mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(msg), duration: const Duration(seconds: 1))); }

  @override
  Widget build(BuildContext context) {
    return Container(
      height: MediaQuery.of(context).size.height * 0.9,
      decoration: const BoxDecoration(color: Colors.white, borderRadius: BorderRadius.vertical(top: Radius.circular(20))),
      child: Column(children: [
        Container(width: 40, height: 4, margin: const EdgeInsets.symmetric(vertical: 8), decoration: BoxDecoration(color: Colors.grey[300], borderRadius: BorderRadius.circular(2))),
        Padding(padding: const EdgeInsets.all(16.0), child: TextField(controller: _inputController, decoration: const InputDecoration(border: OutlineInputBorder(), labelText: "输入要发送的数据", hintText: "请输入数据"))),
        Padding(padding: const EdgeInsets.symmetric(horizontal: 16.0), child: Row(mainAxisAlignment: MainAxisAlignment.spaceEvenly, children: [
          ElevatedButton(onPressed: _toggleDiscovery, child: Text(isScanning ? "停止搜索" : "开始搜索")),
          ElevatedButton(onPressed: isConnected ? _sendData : null, child: const Text("发送数据")),
          ElevatedButton(onPressed: isConnected ? _disconnectDevice : null, child: const Text("断开连接")),
        ])),
        const SizedBox(height: 16),
        Expanded(child: SingleChildScrollView(child: Column(children: [
          Container(margin: const EdgeInsets.symmetric(horizontal: 16), child: ValueListenableBuilder<TextEditingValue>(
            valueListenable: _searchController, builder: (ctx, val, _) => TextField(controller: _searchController,
              decoration: InputDecoration(hintText: '搜索蓝牙设备...', prefixIcon: const Icon(Icons.search, size: 20),
                suffixIcon: val.text.isNotEmpty ? IconButton(icon: const Icon(Icons.clear, size: 20), onPressed: _clearSearch) : null,
                border: OutlineInputBorder(borderRadius: BorderRadius.circular(8), borderSide: BorderSide(color: Colors.grey.shade300)),
                focusedBorder: OutlineInputBorder(borderRadius: BorderRadius.circular(8), borderSide: const BorderSide(color: Colors.blue)),
                contentPadding: const EdgeInsets.symmetric(horizontal: 16, vertical: 12))),
          )),
          const SizedBox(height: 12),
          Container(height: isConnected ? 120 : 200, margin: const EdgeInsets.symmetric(horizontal: 16),
            decoration: BoxDecoration(border: Border.all(color: Colors.grey), borderRadius: BorderRadius.circular(8)),
            child: Column(children: [
              Container(padding: const EdgeInsets.all(8), decoration: BoxDecoration(color: Colors.grey[100], borderRadius: const BorderRadius.vertical(top: Radius.circular(8))),
                child: Row(children: [const Icon(Icons.bluetooth, size: 16), const SizedBox(width: 8), Text('蓝牙设备列表 (${filteredDeviceList.length}/${deviceList.length})', style: const TextStyle(fontWeight: FontWeight.bold))])),
              Expanded(child: filteredDeviceList.isEmpty
                ? Center(child: Text(deviceList.isEmpty ? '暂无设备\n点击"开始搜索"查找设备' : '未找到匹配的设备', textAlign: TextAlign.center, style: const TextStyle(color: Colors.grey)))
                : ListView.builder(itemCount: filteredDeviceList.length, itemBuilder: (ctx, i) {
                    BluetoothDevice d = filteredDeviceList[i];
                    return ListTile(dense: true, title: Text(d.platformName.isNotEmpty ? d.platformName : "未知设备", style: const TextStyle(fontSize: 14)),
                      subtitle: Text(d.remoteId.toString(), style: const TextStyle(fontSize: 12)), onTap: () => _connectToDevice(d),
                      trailing: connectedDevice == d ? const Icon(Icons.check_circle, color: Colors.green, size: 20) : const Icon(Icons.bluetooth_disabled, size: 16, color: Colors.grey));
                  })),
            ])),
          const SizedBox(height: 16),
          Row(children: [
            Expanded(child: Container(height: 120, margin: const EdgeInsets.only(left: 16, right: 8), padding: const EdgeInsets.all(8),
              decoration: BoxDecoration(border: Border.all(color: Colors.grey), borderRadius: BorderRadius.circular(8)),
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [Row(children: [const Icon(Icons.send, size: 14, color: Colors.blue), const SizedBox(width: 4), const Text('发送数据', style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold))]), const Divider(height: 8), Expanded(child: SingleChildScrollView(child: Text(sendData, style: const TextStyle(fontSize: 10))))]))),
            Expanded(child: Container(height: 120, margin: const EdgeInsets.only(left: 8, right: 16), padding: const EdgeInsets.all(8),
              decoration: BoxDecoration(border: Border.all(color: Colors.grey), borderRadius: BorderRadius.circular(8)),
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [Row(children: [const Icon(Icons.download, size: 14, color: Colors.green), const SizedBox(width: 4), const Text('接收数据', style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold))]), const Divider(height: 8), Expanded(child: SingleChildScrollView(child: Text(receiveData, style: const TextStyle(fontSize: 10))))]))),
          ]),
          const SizedBox(height: 16),
          Padding(padding: const EdgeInsets.symmetric(horizontal: 16.0), child: SizedBox(width: double.infinity, child: ElevatedButton.icon(onPressed: _clearLog, icon: const Icon(Icons.clear_all, size: 16), label: const Text("清除日志"), style: ElevatedButton.styleFrom(padding: const EdgeInsets.symmetric(vertical: 8))))),
          if (isConnected) ...[
            const SizedBox(height: 16), const Divider(thickness: 1, indent: 16, endIndent: 16),
            _buildCommandStatusPanel(), const SizedBox(height: 12),
            Container(padding: const EdgeInsets.all(16), child: Row(mainAxisAlignment: MainAxisAlignment.center, children: [const Icon(Icons.control_camera, color: Colors.blue), const SizedBox(width: 8), const Text('设备控制', style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold, color: Colors.blue))])),
            _buildControlButtons(), const SizedBox(height: 20),
          ],
          if (isConnected) ...[
            const SizedBox(height: 16), const Divider(thickness: 1, indent: 16, endIndent: 16),
            Container(padding: const EdgeInsets.all(16), child: Row(mainAxisAlignment: MainAxisAlignment.center, children: [const Icon(Icons.show_chart, color: Colors.blue), const SizedBox(width: 8), const Text('实时传感器数据', style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold, color: Colors.blue))])),
            _buildChartToggleButtons(), _buildChartLegend(), _buildMultiSensorCharts(), const SizedBox(height: 20),
          ],
        ]))),
      ]),
    );
  }
}
