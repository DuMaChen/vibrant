import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/foundation.dart';
import 'package:crypto/crypto.dart';
import 'package:http/http.dart' as http;
import 'package:path/path.dart' as p;
import 'api_service.dart';

class ChunkInfo {
  final int index;
  final int start;
  final int end;
  final String fileMD5;
  final String filePath;

  ChunkInfo({
    required this.index,
    required this.start,
    required this.end,
    required this.fileMD5,
    required this.filePath,
  });
}

class FileProcessResult {
  final String md5;
  final int totalChunks;
  final List<ChunkInfo> chunks;
  final int fileSize;

  FileProcessResult({
    required this.md5,
    required this.totalChunks,
    required this.chunks,
    required this.fileSize,
  });
}

class UploadManager {
  static final UploadManager _instance = UploadManager._internal();
  factory UploadManager() => _instance;
  UploadManager._internal();

  static const int _chunkSize = 2 * 1024 * 1024; // 2MB
  static const int _maxConcurrency = 3;
  static const int _maxRetries = 5;

  // 模拟并发队列
  final List<ChunkInfo> _pendingChunks = [];
  int _activeUploads = 0;
  
  // 进度回调
  Function(double)? onProgress;
  Function(Map<String, dynamic>)? onComplete;
  Function(String)? onError;

  int _totalChunksToUpload = 0;
  int _completedChunksCount = 0;

  String? _currentFileMD5;
  String? _currentFilePath;
  Map<String, String>? _currentFields;

  /// 开始高并发分片上传
  Future<void> startUpload(String filePath, {Map<String, String>? fields, Function(double)? onProgress, Function(Map<String, dynamic>)? onComplete, Function(String)? onError}) async {
    this.onProgress = onProgress;
    this.onComplete = onComplete;
    this.onError = onError;
    _currentFilePath = filePath;
    _currentFields = fields;

    try {
      // 1. 在 Isolate 中计算 MD5 和分片信息
      final result = await compute(_processFile, filePath);
      _currentFileMD5 = result.md5;
      _totalChunksToUpload = result.totalChunks;
      _completedChunksCount = 0;
      _pendingChunks.clear();
      _pendingChunks.addAll(result.chunks);

      // 2. 调度上传
      _scheduleUploads();
    } catch (e) {
      onError?.call('文件处理失败: $e');
    }
  }

  /// Isolate 处理函数：计算 MD5 与分片
  static Future<FileProcessResult> _processFile(String filePath) async {
    final file = File(filePath);
    final length = await file.length();
    
    // 计算 MD5
    final stream = file.openRead();
    final hash = await md5.bind(stream).first;
    final fileMD5 = hash.toString();

    // 计算分片
    final chunks = <ChunkInfo>[];
    int totalChunks = (length / _chunkSize).ceil();
    if (totalChunks == 0) totalChunks = 1; // 至少一片

    for (int i = 0; i < totalChunks; i++) {
      int start = i * _chunkSize;
      int end = (start + _chunkSize < length) ? start + _chunkSize : length;
      chunks.add(ChunkInfo(
        index: i,
        start: start,
        end: end,
        fileMD5: fileMD5,
        filePath: filePath,
      ));
    }

    return FileProcessResult(
      md5: fileMD5,
      totalChunks: totalChunks,
      chunks: chunks,
      fileSize: length,
    );
  }

  void _scheduleUploads() {
    while (_activeUploads < _maxConcurrency && _pendingChunks.isNotEmpty) {
      final chunk = _pendingChunks.removeAt(0);
      _uploadChunkWithRetry(chunk, 0);
    }
  }

  Future<void> _uploadChunkWithRetry(ChunkInfo chunk, int retryCount) async {
    _activeUploads++;
    try {
      await _uploadSingleChunk(chunk);
      
      _completedChunksCount++;
      onProgress?.call(_completedChunksCount / _totalChunksToUpload);
      _activeUploads--;
      
      if (_completedChunksCount == _totalChunksToUpload) {
        _mergeChunks();
      } else {
        _scheduleUploads();
      }
    } catch (e) {
      _activeUploads--;
      if (retryCount < _maxRetries) {
        // 指数退避重试 (1s, 2s, 4s...)
        final delay = Duration(seconds: 1 << retryCount);
        print('Chunk ${chunk.index} upload failed, retrying in ${delay.inSeconds}s... ($e)');
        await Future.delayed(delay);
        _uploadChunkWithRetry(chunk, retryCount + 1);
      } else {
        onError?.call('分片 ${chunk.index} 上传失败，已达最大重试次数');
        // 清空队列，停止上传
        _pendingChunks.clear();
      }
    }
  }

  Future<void> _uploadSingleChunk(ChunkInfo chunk) async {
    final file = File(chunk.filePath);
    final stream = file.openRead(chunk.start, chunk.end);
    final length = chunk.end - chunk.start;

    final token = await ApiService.getToken();
    final baseUrl = await ApiService.getBaseUrl();
    
    var request = http.MultipartRequest('POST', Uri.parse('$baseUrl/user/records/chunk'));
    if (token != null) {
      request.headers['Authorization'] = 'Bearer $token';
    }
    
    request.fields['fileMD5'] = chunk.fileMD5;
    request.fields['chunkIndex'] = chunk.index.toString();
    
    request.files.add(http.MultipartFile(
      'chunkData',
      stream,
      length,
      filename: '${chunk.fileMD5}-${chunk.index}',
    ));

    final streamedResponse = await request.send();
    final response = await http.Response.fromStream(streamedResponse);

    if (response.statusCode < 200 || response.statusCode >= 300) {
      throw Exception('HTTP ${response.statusCode}');
    }
  }

  Future<void> _mergeChunks() async {
    try {
      final token = await ApiService.getToken();
      final baseUrl = await ApiService.getBaseUrl();
      
      final body = {
        'fileMD5': _currentFileMD5,
        'totalChunks': _totalChunksToUpload,
        'originalName': p.basename(_currentFilePath!),
      };
      
      if (_currentFields != null) {
        body.addAll(_currentFields!);
      }

      final response = await http.post(
        Uri.parse('$baseUrl/user/records/merge'),
        headers: {
          'Content-Type': 'application/json',
          if (token != null) 'Authorization': 'Bearer $token',
        },
        body: json.encode(body),
      );

      if (response.statusCode >= 200 && response.statusCode < 300) {
        final result = json.decode(response.body);
        onComplete?.call(result);
      } else {
        throw Exception('Merge failed: ${response.statusCode}');
      }
    } catch (e) {
      onError?.call('文件合并失败: $e');
    }
  }
}
