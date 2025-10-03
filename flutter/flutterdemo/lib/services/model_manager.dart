import 'dart:io';
import 'dart:convert';
import 'package:flutter/services.dart';
import 'package:path_provider/path_provider.dart';
import 'package:tflite_flutter/tflite_flutter.dart';
import 'package:file_picker/file_picker.dart';
import 'package:shared_preferences/shared_preferences.dart';

class ModelManager {
  static final ModelManager _instance = ModelManager._internal();
  factory ModelManager() => _instance;
  ModelManager._internal();

  Interpreter? _interpreter;
  String? _currentModelPath;
  bool _isModelLoaded = false;
  // 新增：标准化参数（6个特征对应的mean和std）
  List<double>? _scalerMean;
  List<double>? _scalerStd;
  // 新增：类别映射（index→类别名称，如0→downstairs）
  Map<int, String>? _labelMap;

  // 模型与资源路径配置
  static const String defaultModelName = 'lightweight_activity_model.tflite';
  static const String scalerFileName = 'scaler_info.json';
  static const String labelFileName = 'label_map.txt';
  static const String modelPreferenceKey = 'selected_model_path';

  /// 获取当前模型是否已加载
  bool get isModelLoaded => _isModelLoaded;
  /// 获取类别映射（供外部解析结果）
  Map<int, String>? get labelMap => _labelMap;

  /// 初始化：加载模型+标准化参数+类别映射
  Future<void> initialize() async {
    try {
      await _loadSavedModel(); // 加载模型
      await _loadScalerInfo(); // 加载标准化参数
      await _loadLabelMap();   // 加载类别映射
      print('ModelManager初始化完成：模型+标准化+类别映射均加载成功');
    } catch (e) {
      print('ModelManager初始化失败: $e');
      throw Exception('ModelManager初始化失败: $e');
    }
  }

  /// 加载保存的模型路径（优先用户选择，无则加载默认）
  Future<void> _loadSavedModel() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      final savedPath = prefs.getString(modelPreferenceKey);
      if (savedPath != null && await File(savedPath).exists()) {
        await loadModel(savedPath);
      } else {
        await _loadDefaultModel();
      }
    } catch (e) {
      print('加载保存的模型失败: $e');
      await _loadDefaultModel();
    }
  }

  /// 从assets加载默认模型到应用目录
  Future<void> _loadDefaultModel() async {
    try {
      final appDir = await getApplicationDocumentsDirectory();
      final modelFile = File('${appDir.path}/$defaultModelName');

      // 若应用目录无模型，从assets复制
      if (!await modelFile.exists()) {
        final byteData = await rootBundle.load('assets/models/$defaultModelName');
        await modelFile.writeAsBytes(byteData.buffer.asUint8List());
      }

      await loadModel(modelFile.path);
    } catch (e) {
      print('加载默认模型失败: $e');
      throw Exception('无法加载默认模型: $e');
    }
  }

  /// 新增：加载scaler_info.json（标准化参数）
  Future<void> _loadScalerInfo() async {
    try {
      // 从assets读取scaler_info.json
      final byteData = await rootBundle.load('assets/models/$scalerFileName');
      final jsonString = utf8.decode(byteData.buffer.asUint8List());
      final jsonData = json.decode(jsonString) as Map<String, dynamic>;

      // 解析mean和std（确保顺序与6个特征一致：gyroX_dps→gyroY_dps→gyroZ_dps→accelX_mg→accelY_mg→accelZ_mg）
      _scalerMean = (jsonData['mean'] as List<dynamic>).cast<double>();
      _scalerStd = (jsonData['std'] as List<dynamic>).cast<double>();

      // 校验维度（必须为6个）
      if (_scalerMean!.length != 6 || _scalerStd!.length != 6) {
        throw Exception('scaler_info维度错误：需6个特征的mean/std，实际mean=${_scalerMean!.length}个，std=${_scalerStd!.length}个');
      }
      print('标准化参数加载成功：mean=$_scalerMean, std=$_scalerStd');
    } catch (e) {
      print('加载scaler_info失败: $e');
      throw Exception('加载标准化参数失败: $e');
    }
  }

  /// 新增：加载label_map.txt（类别映射）
  Future<void> _loadLabelMap() async {
    try {
      // 从assets读取label_map.txt
      final byteData = await rootBundle.load('assets/models/$labelFileName');
      final text = utf8.decode(byteData.buffer.asUint8List());
      final lines = text.split('\n').where((line) => line.trim().isNotEmpty).toList();

      _labelMap = {};
      for (final line in lines) {
        final parts = line.trim().split(',');
        if (parts.length != 2) {
          print('忽略无效的label行: $line');
          continue;
        }
        final index = int.tryParse(parts[0]);
        final name = parts[1].trim();
        if (index != null && name.isNotEmpty) {
          _labelMap![index] = name;
        }
      }

      if (_labelMap!.isEmpty) {
        throw Exception('label_map.txt无有效类别数据');
      }
      print('类别映射加载成功：$_labelMap');
    } catch (e) {
      print('加载label_map失败: $e');
      throw Exception('加载类别映射失败: $e');
    }
  }

  /// 辅助函数：判断两个List的元素内容是否完全一致（支持数字类型）
  bool _listEquals(List<dynamic> list1, List<dynamic> list2) {
    if (list1.length != list2.length) return false;
    for (int i = 0; i < list1.length; i++) {
      // 处理数字类型的精度问题（如int和double的1 vs 1.0）
      if (list1[i] is num && list2[i] is num) {
        if ((list1[i] as num).toDouble() != (list2[i] as num).toDouble()) {
          return false;
        }
      } else if (list1[i] != list2[i]) {
        return false;
      }
    }
    return true;
  }

  /// 加载指定路径的模型（复用原有逻辑，新增输出维度校验）
  Future<void> loadModel(String modelPath) async {
    try {
      _interpreter?.close(); // 释放旧模型
      final modelFile = File(modelPath);
      if (!await modelFile.exists()) {
        throw Exception('模型文件不存在: $modelPath');
      }

      // 加载模型并获取输入输出张量
      _interpreter = Interpreter.fromFile(modelFile);
      final inputTensor = _interpreter!.getInputTensor(0);
      final outputTensor = _interpreter!.getOutputTensor(0);
      final inputShape = inputTensor.shape; // 实际输入维度（如[1,6]）
      final expectedInputShape = [1, 6];    // 期望输入维度

      // 核心修改：用元素比较替代引用比较，同时增加维度长度校验
      if (inputShape.length != expectedInputShape.length) {
        throw Exception(
            '模型输入维度长度错误：需${expectedInputShape.length}维，实际${inputShape.length}维（维度：${inputShape}）'
        );
      }
      if (!_listEquals(inputShape, expectedInputShape)) {
        throw Exception(
            '模型输入维度错误：需${expectedInputShape.toString()}，实际${inputShape.toString()}'
        );
      }

      // 输出维度校验（保留原有逻辑，优化日志）
      if (outputTensor.shape.length != 2 || outputTensor.shape[0] != 1) {
        throw Exception(
            '模型输出维度错误：需[1,N]（N为类别数），实际${outputTensor.shape.toString()}'
        );
      }

      // 模型加载成功后的逻辑（保留原有）
      _currentModelPath = modelPath;
      _isModelLoaded = true;
      final prefs = await SharedPreferences.getInstance();
      await prefs.setString(modelPreferenceKey, modelPath);
      print(
          '模型加载成功: $modelPath\n'
              '输入维度：${inputShape.toString()}（符合期望${expectedInputShape.toString()}）\n'
              '输出维度：${outputTensor.shape.toString()}'
      );
    } catch (e) {
      _isModelLoaded = false;
      _currentModelPath = null;
      print('模型加载失败: $e');
      throw Exception('模型加载失败: $e');
    }
  }

  /// 核心修改：模型预测（6特征输入+标准化+输出类别概率）
  /// 返回值：Map<String, dynamic> - 包含最大概率、类别索引、类别名称
  Map<String, dynamic>? predict(List<double> inputData) {
    if (!_isModelLoaded || _interpreter == null || _scalerMean == null || _scalerStd == null || _labelMap == null) {
      print('预测前置条件不满足：模型未加载/标准化参数缺失/类别映射缺失');
      return null;
    }

    // 1. 校验输入特征数（必须为6个六轴特征）
    if (inputData.length != 6) {
      print('输入特征数错误：需6个，实际${inputData.length}个');
      return null;
    }

    try {
      // 2. 输入特征标准化：(input - mean) / std（避免除零，std<1e-6时用1e-6）
      final scaledInput = List<double>.generate(6, (i) {
        final std = _scalerStd![i] < 1e-6 ? 1e-6 : _scalerStd![i];
        return (inputData[i] - _scalerMean![i]) / std;
      });

      // 3. 准备输入输出张量（输入[1,6]，输出[1, N]，N为类别数）
      final input = [scaledInput];
      final outputShape = _interpreter!.getOutputTensor(0).shape;
      final output = List<double>.filled(outputShape[1], 0.0).reshape(outputShape);

      // 4. 执行推理
      _interpreter!.run(input, output);
      final classProbabilities = output[0]; // 类别概率数组，如[0.02, 0.95, 0.03, 0.00, 0.00]

      // 5. 解析结果：找到最大概率对应的类别
      final maxProb = classProbabilities.reduce((double a, double b) => a > b ? a : b); // 明确参数类型
      final maxProbIndex = classProbabilities.indexOf(maxProb);
      final className = _labelMap![maxProbIndex] ?? '未知类别';

// 返回结构化结果
      return {
        'max_probability': maxProb,       // 最大概率（0~1）
        'predicted_index': maxProbIndex,  // 预测类别索引
        'predicted_class': className     // 预测类别名称（如"stepping"）
      };
    } catch (e) {
      print('模型预测失败: $e');
      return null;
    }
  }

  /// 新增：根据类别索引获取类别名称
  String? getClassName(int index) {
    return _labelMap?.containsKey(index) ?? false ? _labelMap![index] : null;
  }

  /// 选择外部模型（复用原有逻辑，新增后需重新加载标准化和类别映射）
  Future<bool> selectAndLoadExternalModel() async {
    try {
      FilePickerResult? result = await FilePicker.platform.pickFiles(
        type: FileType.any,
        dialogTitle: '选择TensorFlow Lite模型文件（.tflite）',
        initialDirectory: await getExternalStorageDirectory().then((dir) => dir?.path ?? null).catchError((_) => null),
      );

      if (result != null && result.files.single.path != null) {
        final selectedPath = result.files.single.path!;
        final fileName = result.files.single.name;

        // 校验文件格式
        if (!fileName.toLowerCase().endsWith('.tflite')) {
          throw Exception('无效格式：请选择.tflite文件');
        }

        // 校验模型有效性
        final testInterpreter = Interpreter.fromFile(File(selectedPath));
        testInterpreter.close();

        // 复制到应用目录并加载
        final appDir = await getApplicationDocumentsDirectory();
        final targetFile = File('${appDir.path}/$fileName');
        await File(selectedPath).copy(targetFile.path);
        await loadModel(targetFile.path);

        // 重新加载标准化参数和类别映射（避免外部模型替换后丢失）
        await _loadScalerInfo();
        await _loadLabelMap();

        return true;
      }
      return false;
    } catch (e) {
      print('选择外部模型失败: $e');
      throw Exception('选择外部模型失败: $e');
    }
  }

  /// 重置为默认模型（复用原有逻辑）
  Future<void> resetToDefaultModel() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      await prefs.remove(modelPreferenceKey);
      await _loadDefaultModel();
      await _loadScalerInfo();
      await _loadLabelMap();
    } catch (e) {
      print('重置默认模型失败: $e');
      throw Exception('重置默认模型失败: $e');
    }
  }

  /// 获取模型信息（新增标准化和类别映射状态）
  Map<String, dynamic> getModelInfo() {
    return {
      'loaded': _isModelLoaded,
      'model_path': _currentModelPath,
      'model_name': _currentModelPath?.split('/').last ?? '未知',
      'scaler_loaded': _scalerMean != null && _scalerStd != null,
      'label_map_loaded': _labelMap != null && _labelMap!.isNotEmpty,
      'label_count': _labelMap?.length ?? 0
    };
  }

  /// 释放资源（复用原有逻辑）
  void dispose() {
    _interpreter?.close();
    _interpreter = null;
    _isModelLoaded = false;
    _currentModelPath = null;
    _scalerMean = null;
    _scalerStd = null;
    _labelMap = null;
  }
}