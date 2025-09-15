import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:fl_chart/fl_chart.dart';
import 'package:path_provider/path_provider.dart';
import 'dart:io';
import 'dart:async';
import 'models/mpu9250_data.dart';
import 'models/ctrl_signal.dart';

class BluetoothWidget extends StatefulWidget {
  const BluetoothWidget({super.key});

  @override
  State<BluetoothWidget> createState() => _BluetoothWidgetState();
}

class _BluetoothWidgetState extends State<BluetoothWidget> {
  List<BluetoothDevice> deviceList = [];
  BluetoothDevice? connectedDevice;
  BluetoothCharacteristic? writeCharacteristic;
  BluetoothCharacteristic? readCharacteristic;
  bool isScanning = false;
  bool isConnected = false;
  
  final TextEditingController _inputController = TextEditingController();
  String sendData = "显示发送的数据";
  String receiveData = "显示接收的数据";
  
  // MPU9250数据相关
  List<AngleDataPoint> angleDataPoints = [];
  MPU9250Data? latestMPU9250Data;
  List<MPU9250Data> sessionData = [];
  DateTime? connectionStartTime;
  String? currentDeviceId;
  
  // 图表显示控制
  static const int maxDataPoints = 50; // 最多显示50个数据点
  Timer? _chartUpdateTimer;
  
  // 控制信号相关
  int _sequenceNumber = 0;
  bool _isRecording = false;
  bool _isDeviceStarted = false;
  bool _isRecordingPaused = false; // 录制暂停状态
  bool _canStartRecording = false; // 是否可以开始录制
  bool _canStopRecording = false;  // 是否可以停止录制
  bool _canResumeRecording = false; // 是否可以恢复录制
  
  @override
  void initState() {
    super.initState();
    _checkPermissions();
  }
  
  @override
  void dispose() {
    _inputController.dispose();
    _chartUpdateTimer?.cancel();
    
    // 清理蓝牙连接
    if (connectedDevice != null) {
      connectedDevice!.disconnect().catchError((error) {
        print('断开连接时出错: $error');
      });
    }
    
    // 清理数据
    sessionData.clear();
    angleDataPoints.clear();
    
    super.dispose();
  }
  
  // 检查权限
  Future<void> _checkPermissions() async {
    Map<Permission, PermissionStatus> statuses = await [
      Permission.bluetoothScan,
      Permission.bluetoothConnect,
      Permission.bluetoothAdvertise,
      Permission.location,
    ].request();
    
    bool allGranted = statuses.values.every((status) => status == PermissionStatus.granted);
    if (!allGranted) {
      _showToast("缺少必要权限，请在设置中授权");
    }
  }
  
  // 开始/停止搜索设备
  Future<void> _toggleDiscovery() async {
    if (!await FlutterBluePlus.isOn) {
      _showToast("蓝牙没启动");
      return;
    }
    
    if (isScanning) {
      await FlutterBluePlus.stopScan();
      setState(() {
        isScanning = false;
      });
      _showToast("搜索设备结束!");
    } else {
      setState(() {
        deviceList.clear();
        isScanning = true;
      });
      _showToast("搜索设备开始...");
      
      await FlutterBluePlus.startScan(timeout: const Duration(seconds: 10));
      
      FlutterBluePlus.scanResults.listen((results) {
        for (ScanResult result in results) {
          if (!deviceList.contains(result.device) && result.device.platformName.isNotEmpty) {
            setState(() {
              deviceList.add(result.device);
            });
          }
        }
      });
      
      // 10秒后自动停止扫描
      Future.delayed(const Duration(seconds: 10), () {
        if (mounted && isScanning) {
          setState(() {
            isScanning = false;
          });
          _showToast("搜索设备结束!");
        }
      });
    }
  }
  
  // 连接设备
  Future<void> _connectToDevice(BluetoothDevice device) async {
    try {
      _showToast("正在连接到 ${device.platformName}...");
      
      // 设置连接超时
      await device.connect(timeout: const Duration(seconds: 15));
      connectedDevice = device;
      
      // 初始化数据会话
      connectionStartTime = DateTime.now();
      currentDeviceId = device.remoteId.toString();
      sessionData.clear();
      angleDataPoints.clear();
      
      // 发现服务
      List<BluetoothService> services = await device.discoverServices();
      
      bool foundCharacteristics = false;
      
      // 查找合适的服务和特征
      for (BluetoothService service in services) {
        for (BluetoothCharacteristic characteristic in service.characteristics) {
          if (characteristic.properties.write) {
            writeCharacteristic = characteristic;
            foundCharacteristics = true;
          }
          if (characteristic.properties.read || characteristic.properties.notify) {
            readCharacteristic = characteristic;
            foundCharacteristics = true;
            // 启用通知
            if (characteristic.properties.notify) {
              await characteristic.setNotifyValue(true);
              characteristic.lastValueStream.listen(
                (value) {
                  _onDataReceived(value);
                },
                onError: (error) {
                  print('数据接收流错误: $error');
                  _showToast('数据接收出错');
                },
              );
            }
          }
        }
      }
      
      if (!foundCharacteristics) {
        throw Exception('未找到合适的蓝牙特征');
      }
      
      setState(() {
        isConnected = true;
      });
      _showToast("连接成功，开始接收传感器数据...");
      
    } catch (e) {
      print('连接设备失败: $e');
      _showToast("连接失败: $e");
      
      // 清理连接状态
      if (connectedDevice != null) {
        try {
          await connectedDevice!.disconnect();
        } catch (disconnectError) {
          print('断开连接时出错: $disconnectError');
        }
      }
      
      setState(() {
        connectedDevice = null;
        isConnected = false;
        writeCharacteristic = null;
        readCharacteristic = null;
      });
    }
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
        writeCharacteristic = null;
        readCharacteristic = null;
      });
      _showToast("设备已断开连接，数据已保存");
    }
  }
  
  // 发送数据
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
      // 转换为字节数组并发送
      List<int> data = signal.toBytes();
      await writeCharacteristic!.write(data);
      
      // 显示发送的数据
      String hexString = data.map((byte) => byte.toRadixString(16).padLeft(2, '0').toUpperCase()).join(' ');
      _appendToSendData('$description: $hexString');
      _showToast("$description 发送成功");
      
      print('发送控制信号: $signal');
      
    } catch (e) {
      _showToast("发送失败: $e");
      print('发送控制信号失败: $e');
    }
  }
  
  // 启动设备 - 发送指令码：0x40 (CTRL_SIGNAL_RESET)
  Future<void> _startDevice() async {
    CtrlSignal signal = CtrlSignal.createStartDeviceSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "启动设备");
    setState(() {
      _isDeviceStarted = true;
      _canStartRecording = true;  // 启动设备后，开始录制按钮启用
      _canStopRecording = false;  // 停止录制按钮禁用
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
    
    CtrlSignal signal = CtrlSignal.createStartRecordingSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "开始录制");
    setState(() {
      _isRecording = true;
      _isRecordingPaused = false;
      _canStartRecording = false; // 开始录制后，该按钮禁用
      _canStopRecording = true;   // 停止录制按钮启用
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
      _canStartRecording = true;  // 停止录制后，开始录制按钮启用
      _canStopRecording = false;  // 停止录制按钮禁用
      _canResumeRecording = false; // 恢复录制按钮禁用
    });
  }
  
  // 暂停录制 - 发送指令码：0x10 (CTRL_SIGNAL_PAUSE)
  Future<void> _pauseRecording() async {
    CtrlSignal signal = CtrlSignal.createPauseRecordingSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "暂停录制");
    setState(() {
      _isRecording = false;
      _isRecordingPaused = true;
      _canStartRecording = false; // 暂停后，开始录制按钮禁用
      _canStopRecording = true;   // 停止录制按钮保持启用
      _canResumeRecording = true; // 恢复录制按钮启用
    });
  }
  
  // 恢复录制 - 发送指令码：0x08 (CTRL_SIGNAL_RESUME)
  Future<void> _resumeRecording() async {
    CtrlSignal signal = CtrlSignal.createResumeRecordingSignal(++_sequenceNumber);
    await _sendControlSignal(signal, "恢复录制");
    setState(() {
      _isRecording = true;
      _isRecordingPaused = false;
      _canStartRecording = false; // 恢复录制后，开始录制按钮禁用
      _canStopRecording = true;   // 停止录制按钮保持启用
      _canResumeRecording = false; // 恢复录制按钮禁用
    });
  }
  
  // 接收数据处理
  void _onDataReceived(List<int> data) {
    try {
      if (!mounted) return;
      
      String hexString = data.map((byte) => byte.toRadixString(16).padLeft(2, '0').toUpperCase()).join(' ');
      _appendToReceiveData(hexString);
      
      // 尝试解析MPU9250数据
      if (data.length == 32) {
        MPU9250Data? mpu9250Data = MPU9250Data.fromBytes(data);
        if (mpu9250Data != null) {
          _processMPU9250Data(mpu9250Data);
          // 减少Toast频率，避免UI卡顿，只在录制状态下显示录制数据计数
          if (_isRecording && sessionData.length % 10 == 0) {
            _showToast("已录制${sessionData.length}条运动数据");
          }
        } else {
          _showToast("数据解析失败");
        }
      } else {
        _showToast("收到数据 $hexString (${data.length}字节)");
      }
    } catch (e) {
      print('数据接收处理错误: $e');
      _showToast("数据处理出错: $e");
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
  
  // 处理MPU9250数据
  void _processMPU9250Data(MPU9250Data data) {
    try {
      // 数据有效性检查
      if (!_isValidAngleData(data)) {
        print('无效的角度数据: $data');
        return;
      }
      
      setState(() {
        latestMPU9250Data = data;
        
        // 只有在录制状态下才将数据添加到会话数据中
        if (_isRecording) {
          // 内存管理：限制会话数据大小
          if (sessionData.length > 10000) {
            // 保留最近的8000条数据
            sessionData = sessionData.sublist(sessionData.length - 8000);
            print('会话数据过多，已清理旧数据');
          }
          sessionData.add(data);
        }
        
        // 添加到图表数据点（实时显示）
        angleDataPoints.add(AngleDataPoint.fromMPU9250Data(data));
        
        // 限制数据点数量，保持图表性能
        if (angleDataPoints.length > maxDataPoints) {
          angleDataPoints.removeRange(0, angleDataPoints.length - maxDataPoints);
        }
      });
      
      // 限制UI更新频率，避免过于频繁的重绘
      _throttleChartUpdate();
      
    } catch (e) {
      print('处理MPU9250数据时出错: $e');
    }
  }
  
  // 数据有效性检查
  bool _isValidAngleData(MPU9250Data data) {
    // 检查角度值是否在合理范围内
    if (data.anglePitch.abs() > 180 || data.angleRoll.abs() > 180 || data.angleYaw.abs() > 180) {
      return false;
    }
    
    // 检查是否为NaN或无穷大
    if (data.anglePitch.isNaN || data.angleRoll.isNaN || data.angleYaw.isNaN ||
        data.anglePitch.isInfinite || data.angleRoll.isInfinite || data.angleYaw.isInfinite) {
      return false;
    }
    
    return true;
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
  
  // 保存录制数据
  Future<void> _saveRecordingData() async {
    if (sessionData.isEmpty) {
      _showToast('没有录制数据需要保存');
      return;
    }
    
    try {
      // 创建文件名：录制时间戳_设备ID_recording.csv
      String timestamp = DateTime.now().millisecondsSinceEpoch.toString();
      String deviceIdClean = currentDeviceId?.replaceAll(':', '').replaceAll('-', '') ?? 'unknown';
      String fileName = '${timestamp}_${deviceIdClean}_recording.csv';
      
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
      Directory dataDir = Directory('${appDocDir.path}/mpu9250_recordings');
      if (!await dataDir.exists()) {
        await dataDir.create(recursive: true);
      }
      
      File file = File('${dataDir.path}/$fileName');
      
      // 写入CSV格式数据
      StringBuffer csvContent = StringBuffer();
      csvContent.writeln('# MPU9250传感器录制数据文件');
      csvContent.writeln('# 录制时间: ${DateTime.now().toIso8601String()}');
      csvContent.writeln('# 设备ID: $currentDeviceId');
      csvContent.writeln('# 录制数据点数量: ${sessionData.length}');
      csvContent.writeln('# 数据格式: CSV');
      csvContent.writeln(MPU9250Data.csvHeader());
      
      for (MPU9250Data data in sessionData) {
        csvContent.writeln(data.toCsvString());
      }
      
      await file.writeAsString(csvContent.toString());
      print('录制数据已保存到: ${file.path}');
      
      // 显示保存成功的提示
      if (mounted) {
        _showToast('录制数据已保存: ${sessionData.length}条记录');
      }
      
    } catch (e) {
      print('保存录制数据失败: $e');
      if (mounted) {
        _showToast('录制数据保存失败: $e');
      }
    }
  }

  // 保存会话数据
  Future<void> _saveSessionData() async {
    if (sessionData.isEmpty || connectionStartTime == null || currentDeviceId == null) {
      return;
    }
    
    try {
      // 创建文件名：连接时间戳_设备ID.dat
      String timestamp = connectionStartTime!.millisecondsSinceEpoch.toString();
      String deviceIdClean = currentDeviceId!.replaceAll(':', '').replaceAll('-', '');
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
      csvContent.writeln(MPU9250Data.csvHeader());
      
      for (MPU9250Data data in sessionData) {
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

  // 构建角度数据图表
  Widget _buildAngleChart() {
    if (angleDataPoints.isEmpty) {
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

    // 准备图表数据
    List<FlSpot> pitchSpots = [];
    List<FlSpot> rollSpots = [];
    List<FlSpot> yawSpots = [];

    for (int i = 0; i < angleDataPoints.length; i++) {
      double x = i.toDouble();
      pitchSpots.add(FlSpot(x, angleDataPoints[i].pitch));
      rollSpots.add(FlSpot(x, angleDataPoints[i].roll));
      yawSpots.add(FlSpot(x, angleDataPoints[i].yaw));
    }

    return Container(
      height: 200,
      padding: const EdgeInsets.all(16),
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
          maxX: (angleDataPoints.length - 1).toDouble(),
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
    );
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
                color: _isRecording ? Colors.red.withOpacity(0.1) : Colors.amber.withOpacity(0.1),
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
                    _isRecording ? Icons.fiber_manual_record : Icons.pause_circle,
                    color: _isRecording ? Colors.red : Colors.amber,
                    size: 16,
                  ),
                  const SizedBox(width: 6),
                  Text(
                    _isRecording ? '正在录制 (${sessionData.length}条数据)' : '录制已暂停 (${sessionData.length}条数据)',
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
                  onPressed: _canStartRecording && !_isRecording && !_isRecordingPaused 
                      ? _startRecording 
                      : (_isRecording ? _pauseRecording : null),
                  icon: Icon(
                    _isRecording ? Icons.pause : Icons.fiber_manual_record, 
                    size: 18
                  ),
                  label: Text(_isRecording ? '暂停录制' : '开始录制'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: _isRecording ? Colors.amber : Colors.orange,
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
  
  // 构建图例
  Widget _buildChartLegend() {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 8),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceEvenly,
        children: [
          _buildLegendItem('俯仰角', Colors.red, latestMPU9250Data?.anglePitch),
          _buildLegendItem('横滚角', Colors.green, latestMPU9250Data?.angleRoll),
          _buildLegendItem('偏航角', Colors.blue, latestMPU9250Data?.angleYaw),
        ],
      ),
    );
  }

  // 图例项构建方法
  Widget _buildLegendItem(String label, Color color, double? value) {
    return Column(
      children: [
        Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Container(
              width: 12,
              height: 2,
              color: color,
            ),
            const SizedBox(width: 4),
            Text(
              label,
              style: const TextStyle(fontSize: 12),
            ),
          ],
        ),
        const SizedBox(height: 2),
        Text(
          value != null ? '${value.toStringAsFixed(1)}°' : '--',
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
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(
          content: Text(message),
          duration: const Duration(seconds: 2),
        ),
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
                            borderRadius: const BorderRadius.vertical(top: Radius.circular(8)),
                          ),
                          child: Row(
                            children: [
                              const Icon(Icons.bluetooth, size: 16),
                              const SizedBox(width: 8),
                              Text(
                                '蓝牙设备列表 (${deviceList.length})',
                                style: const TextStyle(fontWeight: FontWeight.bold),
                              ),
                            ],
                          ),
                        ),
                        Expanded(
                          child: deviceList.isEmpty
                              ? const Center(
                                  child: Text(
                                    '暂无设备\n点击"开始搜索"查找设备',
                                    textAlign: TextAlign.center,
                                    style: TextStyle(color: Colors.grey),
                                  ),
                                )
                              : ListView.builder(
                                  itemCount: deviceList.length,
                                  itemBuilder: (context, index) {
                                    BluetoothDevice device = deviceList[index];
                                    return ListTile(
                                      dense: true,
                                      title: Text(
                                        device.platformName.isNotEmpty ? device.platformName : "未知设备",
                                        style: const TextStyle(fontSize: 14),
                                      ),
                                      subtitle: Text(
                                        device.remoteId.toString(),
                                        style: const TextStyle(fontSize: 12),
                                      ),
                                      onTap: () => _connectToDevice(device),
                                      trailing: connectedDevice == device 
                                          ? const Icon(Icons.check_circle, color: Colors.green, size: 20)
                                          : const Icon(Icons.bluetooth_disabled, size: 16, color: Colors.grey),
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
                                  const Icon(Icons.send, size: 14, color: Colors.blue),
                                  const SizedBox(width: 4),
                                  const Text(
                                    '发送数据',
                                    style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold),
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
                                  const Icon(Icons.download, size: 14, color: Colors.green),
                                  const SizedBox(width: 4),
                                  const Text(
                                    '接收数据',
                                    style: TextStyle(fontSize: 12, fontWeight: FontWeight.bold),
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
                    _buildChartLegend(),
                    Container(
                      height: 300,
                      margin: const EdgeInsets.symmetric(horizontal: 16),
                      decoration: BoxDecoration(
                        border: Border.all(color: Colors.grey.withOpacity(0.3)),
                        borderRadius: BorderRadius.circular(8),
                        color: Colors.grey[50],
                      ),
                      child: _buildAngleChart(),
                    ),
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