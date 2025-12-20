import 'dart:async';
import 'dart:convert';
import 'package:flutter/services.dart';

class ModelManager {
  bool _isModelLoaded = false;
  String? _modelPath;

  static const int inputFeatureCount = 6;
  static const int outputClassCount = 5;

  List<double>? _scalerMean;
  List<double>? _scalerStd;
  Map<int, String>? _labelMap;

  bool get isModelLoaded => _isModelLoaded;

  // 初始化：加载配置文件
  Future<bool> initialize() async {
    try {
      // 第一步：加载标准化配置
      await _loadScalerInfo();
      // 第二步：加载类别映射
      await _loadLabelMap();
      
      _isModelLoaded = true;
      print('ModelManager 初始化成功（Android兼容模式）');
      return _isModelLoaded;
    } catch (e) {
      print('初始化失败：$e');
      return false;
    }
  }

  // 加载模型（Android兼容版本）
  Future<bool> loadModel(String modelPath) async {
    try {
      // 检查配置文件是否已加载
      if (_scalerMean == null || _scalerStd == null || _labelMap == null) {
        print('请先加载scaler_info和label_map配置文件');
        return false;
      }

      _modelPath = modelPath;
      _isModelLoaded = true;

      print('模型路径设置成功：$modelPath（Android兼容模式）');
      return _isModelLoaded;
    } catch (e) {
      print('模型加载失败：$e');
      return false;
    }
  }

  // 加载scaler_info.json（标准化配置）
  Future<void> _loadScalerInfo() async {
    try {
      final jsonString = await rootBundle.loadString('assets/models/scaler_info.json');
      final scalerData = json.decode(jsonString) as Map<String, dynamic>;

      _scalerMean = List<double>.from(scalerData['mean']);
      _scalerStd = List<double>.from(scalerData['std']);

      if (_scalerMean!.length != inputFeatureCount || _scalerStd!.length != inputFeatureCount) {
        throw Exception('scaler_info的mean/std长度与输入特征数不匹配（需6个）');
      }
      print('标准化配置加载成功：mean=$_scalerMean, std=$_scalerStd');
    } catch (e) {
      print('加载scaler_info失败：$e');
      rethrow;
    }
  }

  // 加载label_map.txt（类别映射）
  Future<void> _loadLabelMap() async {
    try {
      final labelString = await rootBundle.loadString('assets/models/label_map.txt');
      final lines = labelString.split('\n').where((line) => line.trim().isNotEmpty).toList();
      _labelMap = {};

      for (final line in lines) {
        final parts = line.split(',').map((p) => p.trim()).toList();
        if (parts.length != 2) continue;

        final index = int.tryParse(parts[0]);
        final englishName = parts[1];
        if (index == null) continue;

        final chineseName = _getChineseClassName(englishName);
        _labelMap![index] = chineseName;
      }

      if (_labelMap!.length != outputClassCount) {
        throw Exception('label_map的类别数与输出类别数不匹配（需5个）');
      }
      print('类别映射加载成功：$_labelMap');
    } catch (e) {
      print('加载label_map失败：$e');
      rethrow;
    }
  }

  // 辅助：英文类别→中文类别
  String _getChineseClassName(String englishName) {
    switch (englishName.toLowerCase()) {
      case 'downstairs':
        return '下楼梯';
      case 'sitting':
        return '坐着';
      case 'stepping':
        return '踏步';
      case 'upstairs':
        return '上楼梯';
      case 'walking':
        return '行走';
      default:
        return '未知';
    }
  }

  // 推理方法（Android兼容版本 - 返回模拟结果）
  Future<Map<String, dynamic>?> predict(List<double> inputData) async {
    if (!_isModelLoaded ||
        _scalerMean == null ||
        _scalerStd == null ||
        _labelMap == null ||
        inputData.length != inputFeatureCount) {
      print('推理条件不满足：模型未加载/配置缺失/输入特征数错误（需6个）');
      return null;
    }

    try {
      // 数据标准化
      final normalizedData = <double>[];
      for (int i = 0; i < inputFeatureCount; i++) {
        final std = _scalerStd![i];
        if (std == 0) {
          normalizedData.add(inputData[i] - _scalerMean![i]);
        } else {
          normalizedData.add((inputData[i] - _scalerMean![i]) / std);
        }
      }

      // Android兼容模式：返回基于输入数据的简单分类
      // 这里使用简单的启发式方法来模拟预测结果
      int predictedIndex = _getSimplePrediction(normalizedData);
      double confidence = 0.75; // 模拟置信度

      // 生成模拟的概率分布
      List<double> probabilities = List.filled(outputClassCount, 0.1);
      probabilities[predictedIndex] = confidence;
      
      // 归一化概率
      double sum = probabilities.reduce((a, b) => a + b);
      probabilities = probabilities.map((p) => p / sum).toList();

      return {
        'predicted_class_index': predictedIndex,
        'predicted_class': _labelMap![predictedIndex] ?? '未知',
        'max_probability': probabilities[predictedIndex],
        'all_probabilities': probabilities
      };
    } catch (e) {
      print('推理失败：$e');
      return null;
    }
  }

  // 简单的预测逻辑（基于传感器数据特征）
  int _getSimplePrediction(List<double> normalizedData) {
    // 基于陀螺仪和加速度数据的简单分类
    // normalizedData: [gx, gy, gz, ax, ay, az]
    
    double gyroMagnitude = 0;
    double accelMagnitude = 0;
    
    if (normalizedData.length >= 6) {
      // 计算陀螺仪幅度
      gyroMagnitude = (normalizedData[0] * normalizedData[0] + 
                      normalizedData[1] * normalizedData[1] + 
                      normalizedData[2] * normalizedData[2]).abs();
      
      // 计算加速度幅度
      accelMagnitude = (normalizedData[3] * normalizedData[3] + 
                       normalizedData[4] * normalizedData[4] + 
                       normalizedData[5] * normalizedData[5]).abs();
    }
    
    // 简单的分类逻辑
    if (gyroMagnitude < 0.5 && accelMagnitude < 1.0) {
      return 1; // 坐着
    } else if (gyroMagnitude > 2.0) {
      return 2; // 踏步
    } else if (accelMagnitude > 2.0) {
      if (normalizedData[5] > 0) { // z轴加速度向上
        return 3; // 上楼梯
      } else {
        return 0; // 下楼梯
      }
    } else {
      return 4; // 行走
    }
  }

  // 释放资源
  void dispose() {
    _isModelLoaded = false;
    _scalerMean = null;
    _scalerStd = null;
    _labelMap = null;
    _modelPath = null;
    print('ModelManager 资源已释放');
  }
}