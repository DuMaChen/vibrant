import 'dart:io';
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

  // 默认模型文件名
  static const String defaultModelName = 'activity_model.tflite';
  static const String modelPreferenceKey = 'selected_model_path';

  /// 获取当前模型是否已加载
  bool get isModelLoaded => _isModelLoaded;

  /// 获取当前模型路径
  String? get currentModelPath => _currentModelPath;

  /// 初始化模型管理器
  Future<void> initialize() async {
    await _loadSavedModel();
  }

  /// 加载保存的模型路径
  Future<void> _loadSavedModel() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      final savedPath = prefs.getString(modelPreferenceKey);

      if (savedPath != null && await File(savedPath).exists()) {
        // 加载用户选择的模型
        await loadModel(savedPath);
      } else {
        // 加载默认模型
        await _loadDefaultModel();
      }
    } catch (e) {
      print('加载保存的模型失败: $e');
      await _loadDefaultModel();
    }
  }

  /// 从assets加载默认模型
  Future<void> _loadDefaultModel() async {
    try {
      // 首先检查外部存储是否有模型文件
      final externalPath = await _getExternalModelPath();
      if (externalPath != null && await File(externalPath).exists()) {
        await loadModel(externalPath);
        return;
      }

      // 从assets复制默认模型到应用目录
      final appDir = await getApplicationDocumentsDirectory();
      final modelFile = File('${appDir.path}/$defaultModelName');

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

  /// 获取外部存储模型路径
  Future<String?> _getExternalModelPath() async {
    try {
      final externalDir = await getExternalStorageDirectory();
      if (externalDir != null) {
        return '${externalDir.path}/$defaultModelName';
      }
    } catch (e) {
      print('获取外部存储路径失败: $e');
    }
    return null;
  }

  /// 加载指定路径的模型
  Future<void> loadModel(String modelPath) async {
    try {
      // 释放之前的模型
      _interpreter?.close();

      final modelFile = File(modelPath);
      if (!await modelFile.exists()) {
        throw Exception('模型文件不存在: $modelPath');
      }

      // 加载新模型
      _interpreter = Interpreter.fromFile(modelFile);
      _currentModelPath = modelPath;
      _isModelLoaded = true;

      // 保存模型路径到偏好设置
      final prefs = await SharedPreferences.getInstance();
      await prefs.setString(modelPreferenceKey, modelPath);

      print('模型加载成功: $modelPath');
    } catch (e) {
      _isModelLoaded = false;
      _currentModelPath = null;
      print('模型加载失败: $e');
      throw Exception('模型加载失败: $e');
    }
  }

  /// 选择并加载外部模型文件
  Future<bool> selectAndLoadExternalModel() async {
    try {
      FilePickerResult? result = await FilePicker.platform.pickFiles(
        type: FileType.any,  // 使用 any 类型
        dialogTitle: '选择TensorFlow Lite模型文件（.tflite）',
        // 可以添加初始目录提示
        initialDirectory: await getExternalStorageDirectory()
            .then((dir) => dir?.path ?? null)
            .catchError((_) => null),
      );

      if (result != null && result.files.single.path != null) {
        final selectedPath = result.files.single.path!;
        final fileName = result.files.single.name;

        // 验证文件扩展名
        if (!fileName.toLowerCase().endsWith('.tflite')) {
          // 显示错误提示
          throw Exception('无效的文件格式。请选择 .tflite 格式的模型文件');
        }

        // 验证文件是否为有效的 TFLite 模型
        try {
          // 尝试加载模型以验证其有效性
          final testInterpreter = Interpreter.fromFile(File(selectedPath));
          testInterpreter.close();
        } catch (e) {
          throw Exception('无效的 TensorFlow Lite 模型文件');
        }

        // 复制文件到应用目录
        final appDir = await getApplicationDocumentsDirectory();
        final targetFile = File('${appDir.path}/$fileName');

        await File(selectedPath).copy(targetFile.path);

        // 加载新模型
        await loadModel(targetFile.path);
        return true;
      }
      return false;
    } catch (e) {
      print('选择外部模型失败: $e');
      throw Exception('选择外部模型失败: $e');
    }
  }

  /// 重置为默认模型
  Future<void> resetToDefaultModel() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      await prefs.remove(modelPreferenceKey);
      await _loadDefaultModel();
    } catch (e) {
      print('重置默认模型失败: $e');
      throw Exception('重置默认模型失败: $e');
    }
  }

  /// 使用模型进行预测
// 在predict方法中添加输入维度校验
  List<double>? predict(List<double> inputData) {
    if (!_isModelLoaded || _interpreter == null) {
      print('模型未加载，无法进行预测');
      return null;
    }

    // 校验输入特征数量是否为15个
    if (inputData.length != 15) {
      print('输入特征数量错误，期望15个，实际${inputData.length}个');
      return null;
    }

    try {
      // 准备输入数据（15个特征值）
      var input = [inputData]; // 形状为 [1, 15]
      // 根据模型输出维度调整，假设输出为单值
      var output = List.filled(1, 0.0).reshape([1, 1]);

      // 运行推理
      _interpreter!.run(input, output);

      return output[0].cast<double>();
    } catch (e) {
      print('模型预测失败: $e');
      return null;
    }
  }

  /// 获取模型信息
  Map<String, dynamic> getModelInfo() {
    if (!_isModelLoaded) {
      return {
        'loaded': false,
        'path': null,
        'name': null,
      };
    }

    final fileName = _currentModelPath?.split('/').last ?? '未知';
    return {
      'loaded': true,
      'path': _currentModelPath,
      'name': fileName,
    };
  }

  /// 释放资源
  void dispose() {
    _interpreter?.close();
    _interpreter = null;
    _isModelLoaded = false;
    _currentModelPath = null;
  }
}