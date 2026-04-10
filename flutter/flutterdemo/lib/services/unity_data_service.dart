import 'dart:convert';
import 'dart:io';
import 'dart:math' as math;
import 'package:flutter/foundation.dart';
import 'package:flutter_unity_widget/flutter_unity_widget.dart';
import 'package:path_provider/path_provider.dart';
import '../models/mpu9250_data.dart';

/// Unity数据服务 - 管理Flutter与Unity之间的数据通信
/// 负责数据序列化、Unity场景控制和运动数据可视化
class UnityDataService {
  static final UnityDataService _instance = UnityDataService._internal();
  factory UnityDataService() => _instance;
  UnityDataService._internal();

  /// Unity Controller引用
  UnityWidgetController? _controller;
  
  /// Unity是否已初始化
  bool _isInitialized = false;
  
  /// Unity是否正在加载
  bool _isLoading = false;
  
  /// 最后一次错误信息
  String? _lastError;
  
  /// 获取初始化状态
  bool get isInitialized => _isInitialized;
  
  /// 获取加载状态
  bool get isLoading => _isLoading;
  
  /// 获取最后的错误
  String? get lastError => _lastError;
  
  /// 获取Unity Controller
  UnityWidgetController? get controller => _controller;

  /// Unity场景中的游戏对象名称
  static const String gameObjectName = 'SkeletonController';
  
  /// Unity方法名
  static const String updatePostureMethod = 'UpdatePosture';

  /// 设置Unity Controller
  void setController(UnityWidgetController controller) {
    _controller = controller;
    _isInitialized = true;
    _isLoading = false;
    _lastError = null;
    debugPrint('UnityDataService: Controller已设置');
  }

  /// 清除Controller
  void clearController() {
    _controller = null;
    _isInitialized = false;
    debugPrint('UnityDataService: Controller已清除');
  }

  /// 设置加载状态
  void setLoading(bool loading) {
    _isLoading = loading;
  }

  /// 设置错误信息
  void setError(String? error) {
    _lastError = error;
    _isLoading = false;
    debugPrint('UnityDataService: 错误 - $error');
  }

  /// 发送消息到Unity
  /// [gameObject] Unity中的游戏对象名称
  /// [methodName] Unity脚本中的方法名
  /// [message] 要发送的消息（字符串）
  Future<bool> postMessage(String gameObject, String methodName, String message) async {
    if (_controller == null) {
      setError('Unity未初始化');
      return false;
    }
    
    try {
      await _controller!.postMessage(gameObject, methodName, message);
      debugPrint('UnityDataService: 消息已发送到 $gameObject.$methodName');
      return true;
    } catch (e) {
      setError('发送消息失败: $e');
      return false;
    }
  }

  /// 发送JSON消息到Unity
  Future<bool> postJsonMessage(String gameObject, String methodName, Map<String, dynamic> message) async {
    if (_controller == null) {
      setError('Unity未初始化');
      return false;
    }
    
    try {
      await _controller!.postJsonMessage(gameObject, methodName, message);
      debugPrint('UnityDataService: JSON消息已发送到 $gameObject.$methodName');
      return true;
    } catch (e) {
      setError('发送JSON消息失败: $e');
      return false;
    }
  }

  /// 将MPU9250数据转换为Unity姿态数据格式
  /// Unity期望格式: {t: timestamp, j: [px, py, pz, qx, qy, qz, qw, conf, ...]}
  static Map<String, dynamic> convertMPU9250ToPostureData(MPU9250Data data) {
    // 从角度计算四元数
    // 注意：这里使用简化的转换，实际可能需要根据坐标系进行调整
    final quaternion = _eulerToQuaternion(
      data.anglePitch * 3.14159 / 180.0,  // 转换为弧度
      data.angleRoll * 3.14159 / 180.0,
      data.angleYaw * 3.14159 / 180.0,
    );
    
    return {
      't': data.timestamp,
      'j': [
        0.0, 0.0, 0.0,  // position (px, py, pz) - 暂时使用0
        quaternion[0], quaternion[1], quaternion[2], quaternion[3],  // quaternion (qx, qy, qz, qw)
        1.0,  // confidence
      ],
    };
  }

  /// 将MPU9250数据列表转换为Unity姿态数据列表
  static List<Map<String, dynamic>> convertMPU9250ListToPostureData(List<MPU9250Data> dataList) {
    return dataList.map((data) => convertMPU9250ToPostureData(data)).toList();
  }

  /// 欧拉角转四元数
  /// 返回 [qx, qy, qz, qw]
  static List<double> _eulerToQuaternion(double pitch, double roll, double yaw) {
    // 计算半角
    double cy = math.cos(yaw / 2);
    double sy = math.sin(yaw / 2);
    double cp = math.cos(pitch / 2);
    double sp = math.sin(pitch / 2);
    double cr = math.cos(roll / 2);
    double sr = math.sin(roll / 2);

    // 四元数计算 (Unity使用左手坐标系，可能需要调整)
    double qw = cr * cp * cy + sr * sp * sy;
    double qx = sr * cp * cy - cr * sp * sy;
    double qy = cr * sp * cy + sr * cp * sy;
    double qz = cr * cp * sy - sr * sp * cy;

    return [qx, qy, qz, qw];
  }

  /// 发送单个姿态数据到Unity
  Future<bool> sendPostureData(MPU9250Data data) async {
    final postureData = convertMPU9250ToPostureData(data);
    return postJsonMessage(gameObjectName, updatePostureMethod, postureData);
  }

  /// 发送姿态数据JSON字符串到Unity
  Future<bool> sendPostureJsonString(String jsonString) async {
    return postMessage(gameObjectName, updatePostureMethod, jsonString);
  }

  /// 发送运动轨迹数据到Unity
  /// [trajectoryData] 轨迹数据列表，每个元素包含时间和位置/旋转信息
  Future<bool> sendTrajectoryData(List<Map<String, dynamic>> trajectoryData) async {
    final message = {
      'type': 'trajectory',
      'data': trajectoryData,
    };
    return postJsonMessage(gameObjectName, 'LoadTrajectory', message);
  }

  /// 从文件读取运动数据并发送到Unity
  /// 支持 JSON 和 CSV 格式
  Future<bool> loadAndSendFromFile(String filePath) async {
    try {
      final file = File(filePath);
      if (!await file.exists()) {
        setError('文件不存在: $filePath');
        return false;
      }

      final content = await file.readAsString();
      final extension = filePath.split('.').last.toLowerCase();
      
      List<Map<String, dynamic>> postureDataList;
      
      if (extension == 'json') {
        postureDataList = await parseJsonFile(content);
      } else if (extension == 'csv') {
        postureDataList = await parseCsvFile(content);
      } else {
        setError('不支持的文件格式: $extension');
        return false;
      }

      if (postureDataList.isEmpty) {
        setError('文件中没有有效的运动数据');
        return false;
      }

      // 发送轨迹数据
      return sendTrajectoryData(postureDataList);
    } catch (e) {
      setError('读取文件失败: $e');
      return false;
    }
  }

  /// 解析JSON格式的运动数据文件
  static Future<List<Map<String, dynamic>>> parseJsonFile(String content) async {
    try {
      final data = json.decode(content);
      
      // 支持多种JSON格式
      if (data is List) {
        // 直接是数据列表
        return data.map((item) {
          if (item is Map<String, dynamic>) {
            return _normalizePostureData(item);
          }
          return <String, dynamic>{};
        }).where((item) => item.isNotEmpty).toList();
      } else if (data is Map<String, dynamic>) {
        // 可能包含data字段或records字段
        final list = data['data'] ?? data['records'] ?? data['samples'];
        if (list is List) {
          return list.map((item) {
            if (item is Map<String, dynamic>) {
              return _normalizePostureData(item);
            }
            return <String, dynamic>{};
          }).where((item) => item.isNotEmpty).toList();
        }
      }
      
      return [];
    } catch (e) {
      debugPrint('解析JSON文件失败: $e');
      return [];
    }
  }

  /// 解析CSV格式的运动数据文件
  static Future<List<Map<String, dynamic>>> parseCsvFile(String content) async {
    try {
      final lines = content.split('\n');
      if (lines.isEmpty) return [];

      // 解析表头
      final headers = lines[0].split(',').map((h) => h.trim()).toList();
      
      final List<Map<String, dynamic>> result = [];
      
      for (int i = 1; i < lines.length; i++) {
        final line = lines[i].trim();
        if (line.isEmpty) continue;
        
        final values = line.split(',');
        if (values.length < headers.length) continue;
        
        final Map<String, dynamic> row = {};
        for (int j = 0; j < headers.length; j++) {
          final value = values[j].trim();
          // 尝试解析为数字
          final numValue = num.tryParse(value);
          row[headers[j]] = numValue ?? value;
        }
        
        result.add(_normalizePostureData(row));
      }
      
      return result;
    } catch (e) {
      debugPrint('解析CSV文件失败: $e');
      return [];
    }
  }

  /// 标准化姿态数据格式
  static Map<String, dynamic> _normalizePostureData(Map<String, dynamic> data) {
    // 如果已经是标准格式，直接返回
    if (data.containsKey('t') && data.containsKey('j')) {
      return data;
    }
    
    // 从各种可能的字段名中提取数据
    final timestamp = data['timestamp'] ?? data['t'] ?? data['time'] ?? 0;
    
    // 提取角度或四元数数据
    double? pitch = _tryParseDouble(data['pitch'] ?? data['anglePitch'] ?? data['Pitch']);
    double? roll = _tryParseDouble(data['roll'] ?? data['angleRoll'] ?? data['Roll']);
    double? yaw = _tryParseDouble(data['yaw'] ?? data['angleYaw'] ?? data['Yaw']);
    
    // 提取加速度数据
    double? accelX = _tryParseDouble(data['accelX'] ?? data['accelX_mg'] ?? data['ax']);
    double? accelY = _tryParseDouble(data['accelY'] ?? data['accelY_mg'] ?? data['ay']);
    double? accelZ = _tryParseDouble(data['accelZ'] ?? data['accelZ_mg'] ?? data['az']);
    
    // 提取陀螺仪数据
    double? gyroX = _tryParseDouble(data['gyroX'] ?? data['gyroX_dps'] ?? data['gx']);
    double? gyroY = _tryParseDouble(data['gyroY'] ?? data['gyroY_dps'] ?? data['gy']);
    double? gyroZ = _tryParseDouble(data['gyroZ'] ?? data['gyroZ_dps'] ?? data['gz']);
    
    // 计算四元数（如果有角度数据）
    List<double> quaternion = [0, 0, 0, 1]; // 默认单位四元数
    if (pitch != null && roll != null && yaw != null) {
      quaternion = _eulerToQuaternion(
        pitch * 3.14159 / 180.0,
        roll * 3.14159 / 180.0,
        yaw * 3.14159 / 180.0,
      );
    }
    
    return {
      't': timestamp is int ? timestamp : (timestamp as num).toInt(),
      'j': [
        accelX ?? 0.0, accelY ?? 0.0, accelZ ?? 0.0,  // position placeholder
        quaternion[0], quaternion[1], quaternion[2], quaternion[3],
        1.0,  // confidence
      ],
      'raw': {
        'accel': [accelX ?? 0.0, accelY ?? 0.0, accelZ ?? 0.0],
        'gyro': [gyroX ?? 0.0, gyroY ?? 0.0, gyroZ ?? 0.0],
        'angles': [pitch ?? 0.0, roll ?? 0.0, yaw ?? 0.0],
      },
    };
  }

  /// 尝试解析double值
  static double? _tryParseDouble(dynamic value) {
    if (value == null) return null;
    if (value is double) return value;
    if (value is int) return value.toDouble();
    if (value is String) return double.tryParse(value);
    return null;
  }

  /// 将姿态数据序列化为JSON字符串
  static String serializePostureData(Map<String, dynamic> data) {
    return json.encode(data);
  }

  /// 将姿态数据列表序列化为JSON字符串
  static String serializePostureDataList(List<Map<String, dynamic>> dataList) {
    return json.encode(dataList);
  }

  /// 暂停Unity
  Future<void> pause() async {
    await _controller?.pause();
  }

  /// 恢复Unity
  Future<void> resume() async {
    await _controller?.resume();
  }

  /// 卸载Unity
  Future<void> unload() async {
    await _controller?.unload();
    _isInitialized = false;
    _controller = null;
  }

  /// 检查Unity是否就绪
  Future<bool?> isReady() async {
    return await _controller?.isReady();
  }

  /// 检查Unity是否已加载
  Future<bool?> isLoaded() async {
    return await _controller?.isLoaded();
  }

  /// 释放资源
  void dispose() {
    _controller?.dispose();
    _controller = null;
    _isInitialized = false;
    _isLoading = false;
    _lastError = null;
  }
}

/// 运动数据格式转换工具类
class SportsDataConverter {
  /// 从本地文件读取并转换为Unity格式
  static Future<List<Map<String, dynamic>>> loadFromFile(String filePath) async {
    final file = File(filePath);
    if (!await file.exists()) {
      return [];
    }

    final content = await file.readAsString();
    final extension = filePath.split('.').last.toLowerCase();
    
    if (extension == 'json') {
      return UnityDataService.parseJsonFile(content);
    } else if (extension == 'csv') {
      return UnityDataService.parseCsvFile(content);
    }
    
    return [];
  }

  /// 将运动数据保存为JSON文件
  static Future<String> saveToJsonFile(List<Map<String, dynamic>> data, String fileName) async {
    Directory appDocDir;
    try {
      appDocDir = await getApplicationDocumentsDirectory();
    } catch (e) {
      appDocDir = await getApplicationSupportDirectory();
    }
    
    final dir = Directory('${appDocDir.path}/unity_data');
    if (!await dir.exists()) {
      await dir.create(recursive: true);
    }
    
    final file = File('${dir.path}/$fileName');
    await file.writeAsString(json.encode(data));
    
    return file.path;
  }
}
