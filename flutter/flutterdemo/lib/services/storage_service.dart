import 'dart:convert';
import 'dart:io';
import 'package:flutter/foundation.dart';
import 'package:path_provider/path_provider.dart';

class StorageService {
  /// 获取存储目录路径（Android文件系统）
  Future<String> _getStorageDirectory() async {
    try {
      final directory = await getApplicationDocumentsDirectory();
      return directory.path;
    } catch (e) {
      throw Exception('无法获取存储目录: $e');
    }
  }

  /// 获取文件完整路径
  Future<String> _getFilePath(String fileName) async {
    final directory = await _getStorageDirectory();
    return '$directory/$fileName';
  }

  /// 读取JSON文件
  Future<Map<String, dynamic>?> readJsonFile(String fileName) async {
    try {
      return await _readJsonFromFile(fileName);
    } catch (e) {
      if (kDebugMode) {
        print('读取文件失败 ($fileName): $e');
      }
      return null;
    }
  }

  /// 写入JSON文件
  Future<void> writeJsonFile(String fileName, Map<String, dynamic> data) async {
    try {
      await _writeJsonToFile(fileName, data);
    } catch (e) {
      throw Exception('写入文件失败 ($fileName): $e');
    }
  }

  /// 从文件系统读取JSON数据
  Future<Map<String, dynamic>?> _readJsonFromFile(String fileName) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      
      if (!await file.exists()) {
        return null;
      }
      
      final contents = await file.readAsString();
      if (contents.isEmpty) {
        return null;
      }
      
      return json.decode(contents) as Map<String, dynamic>;
    } catch (e) {
      if (kDebugMode) {
        print('从文件读取JSON失败: $e');
      }
      return null;
    }
  }

  /// 向文件系统写入JSON数据
  Future<void> _writeJsonToFile(String fileName, Map<String, dynamic> data) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      
      // 确保目录存在
      await file.parent.create(recursive: true);
      
      final jsonString = json.encode(data);
      await file.writeAsString(jsonString);
    } catch (e) {
      throw Exception('向文件写入JSON失败: $e');
    }
  }

  /// 读取文本文件
  Future<String?> readTextFile(String fileName) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      
      if (!await file.exists()) {
        return null;
      }
      
      return await file.readAsString();
    } catch (e) {
      if (kDebugMode) {
        print('读取文本文件失败 ($fileName): $e');
      }
      return null;
    }
  }

  /// 写入文本文件
  Future<void> writeTextFile(String fileName, String content) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      
      // 确保目录存在
      await file.parent.create(recursive: true);
      
      await file.writeAsString(content);
    } catch (e) {
      throw Exception('写入文本文件失败 ($fileName): $e');
    }
  }

  /// 删除文件
  Future<bool> deleteFile(String fileName) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      
      if (await file.exists()) {
        await file.delete();
        return true;
      }
      return false;
    } catch (e) {
      if (kDebugMode) {
        print('删除文件失败 ($fileName): $e');
      }
      return false;
    }
  }

  /// 检查文件是否存在
  Future<bool> fileExists(String fileName) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      return await file.exists();
    } catch (e) {
      if (kDebugMode) {
        print('检查文件存在性失败 ($fileName): $e');
      }
      return false;
    }
  }

  /// 获取文件大小（字节）
  Future<int?> getFileSize(String fileName) async {
    try {
      final filePath = await _getFilePath(fileName);
      final file = File(filePath);
      
      if (await file.exists()) {
        return await file.length();
      }
      return null;
    } catch (e) {
      if (kDebugMode) {
        print('获取文件大小失败 ($fileName): $e');
      }
      return null;
    }
  }

  /// 列出存储目录中的所有文件
  Future<List<String>> listFiles() async {
    try {
      final directory = await _getStorageDirectory();
      final dir = Directory(directory);
      
      if (!await dir.exists()) {
        return [];
      }
      
      final files = await dir.list().toList();
      return files
          .where((entity) => entity is File)
          .map((entity) => entity.path.split('/').last)
          .toList();
    } catch (e) {
      if (kDebugMode) {
        print('列出文件失败: $e');
      }
      return [];
    }
  }

  /// 获取存储信息（调试用）
  Future<Map<String, dynamic>> getStorageInfo() async {
    try {
      final directory = await _getStorageDirectory();
      final files = await listFiles();
      
      return {
        'platform': 'android',
        'storageType': 'FileSystem',
        'storageDirectory': directory,
        'fileCount': files.length,
        'files': files,
      };
    } catch (e) {
      return {
        'platform': 'android',
        'storageType': 'FileSystem',
        'error': e.toString(),
      };
    }
  }
}