import 'package:flutter/material.dart';
import 'dart:io';
import 'dart:math' as math;
import 'package:image_picker/image_picker.dart';
import 'package:path_provider/path_provider.dart';
import 'package:share_plus/share_plus.dart'; 
import 'services/api_service.dart';
import 'widgets/unity_motion_viewer.dart';
import 'services/unity_data_service.dart';
import 'dart:convert';

// 我的运动页面 - 包含数据文件查看、上传同步和分享功能
import 'services/upload_manager.dart';

class MySportsRecordPage extends StatefulWidget {
  /// 选择模式：true表示用于选择文件返回，false表示正常浏览模式
  final bool selectMode;
  
  const MySportsRecordPage({super.key, this.selectMode = false});

  @override
  State<MySportsRecordPage> createState() => _MySportsRecordPageState();
}

class _MySportsRecordPageState extends State<MySportsRecordPage> with SingleTickerProviderStateMixin {
  late TabController _tabController;
  
  // 本地文件列表
  List<File> _localFiles = [];
  bool _isLoadingLocal = true;
  
  // 云端文件列表
  List<Map<String, dynamic>> _cloudFiles = [];
  bool _isLoadingCloud = true;
  
  String? _errorMessage;
  
  // Unity相关
  final GlobalKey<UnityMotionViewerState> _unityViewerKey = GlobalKey();
  final UnityDataService _unityDataService = UnityDataService();
  bool _unityReady = false;
  bool _isSendingData = false;

  @override
  void initState() {
    super.initState();
    _tabController = TabController(length: 2, vsync: this);
    _loadLocalFiles();
    _loadCloudFiles();
  }

  @override
  void dispose() {
    _tabController.dispose();
    _unityDataService.dispose();
    super.dispose();
  }

  // 加载本地录制的数据文件
  Future<void> _loadLocalFiles() async {
    try {
      Directory appDocDir;
      try {
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        appDocDir = await getApplicationSupportDirectory();
      }

      Directory dataDir = Directory('${appDocDir.path}/multisensor_recordings');

      if (await dataDir.exists()) {
        List<FileSystemEntity> entities = await dataDir.list().toList();
        List<File> files = entities.whereType<File>().toList();
        files.sort((a, b) => b.lastModifiedSync().compareTo(a.lastModifiedSync()));

        if (mounted) {
          setState(() {
            _localFiles = files;
            _isLoadingLocal = false;
          });
        }
      } else {
        if (mounted) {
          setState(() {
            _localFiles = [];
            _isLoadingLocal = false;
          });
        }
      }
    } catch (e) {
      if (mounted) {
        setState(() {
          _isLoadingLocal = false;
          _errorMessage = "加载本地文件失败: ${e.toString()}";
        });
      }
    }
  }

  // 加载云端文件列表
  Future<void> _loadCloudFiles() async {
    try {
      final response = await ApiService.get('/user/records');
      if (mounted) {
        setState(() {
          _cloudFiles = List<Map<String, dynamic>>.from(response ?? []);
          _isLoadingCloud = false;
        });
      }
    } catch (e) {
      if (mounted) {
        setState(() {
          _isLoadingCloud = false;
        });
        print("加载云端记录失败: $e");
      }
    }
  }

  // 上传文件到云端 (使用高并发分片上传)
  Future<void> _uploadFile(File file) async {
    showDialog(
      context: context,
      barrierDismissible: false,
      builder: (context) {
        return StatefulBuilder(
          builder: (context, setStateDialog) {
            return AlertDialog(
              title: const Text('正在上传...'),
              content: Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  const CircularProgressIndicator(),
                  const SizedBox(height: 16),
                  Text('上传中，请勿关闭页面...'),
                ],
              ),
            );
          },
        );
      },
    );

    UploadManager().startUpload(
      file.path,
      fields: {'description': '从手机上传的运动数据'},
      onProgress: (progress) {
        // 可以更新进度条状态
      },
      onComplete: (result) {
        Navigator.pop(context);
        if (mounted) {
          ScaffoldMessenger.of(context).showSnackBar(
            const SnackBar(content: Text('上传成功')),
          );
          _loadCloudFiles();
        }
      },
      onError: (error) {
        Navigator.pop(context);
        if (mounted) {
          ScaffoldMessenger.of(context).showSnackBar(
            SnackBar(content: Text('上传失败: $error')),
          );
        }
      },
    );
  }

  // 下载文件到本地
  Future<void> _downloadCloudFile(String id, String fileName) async {
    try {
      showDialog(
        context: context,
        barrierDismissible: false,
        builder: (context) => const Center(child: CircularProgressIndicator()),
      );

      final response = await ApiService.downloadFile('/user/records/$id/download');
      
      Navigator.pop(context);

      if (response.statusCode == 200) {
        Directory appDocDir;
        try {
          appDocDir = await getApplicationDocumentsDirectory();
        } catch (e) {
          appDocDir = await getApplicationSupportDirectory();
        }
        
        final dataDir = Directory('${appDocDir.path}/multisensor_recordings');
        if (!await dataDir.exists()) {
          await dataDir.create(recursive: true);
        }

        final file = File('${dataDir.path}/$fileName');
        await file.writeAsBytes(response.bodyBytes);

        _loadLocalFiles();
        
        if (mounted) {
          ScaffoldMessenger.of(context).showSnackBar(
            SnackBar(content: Text('下载成功: $fileName')),
          );
        }
      } else {
        throw Exception('下载失败，状态码: ${response.statusCode}');
      }
    } catch (e) {
      if (mounted && Navigator.canPop(context)) {
        Navigator.pop(context);
      }
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('下载失败: ${e.toString()}')),
        );
      }
    }
  }

  // 删除云端文件
  Future<void> _deleteCloudFile(String id) async {
    try {
      await ApiService.delete('/user/records/$id');
      _loadCloudFiles();
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('云端记录已删除')),
        );
      }
    } catch (e) {
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('删除失败: ${e.toString()}')),
        );
      }
    }
  }

  // 分享文件
  Future<void> _shareFile(File file) async {
    try {
      XFile xFile = XFile(file.path);
      await Share.shareXFiles([xFile], text: '分享传感器数据文件: ${file.path.split('/').last}');
    } catch (e) {
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('分享失败: ${e.toString()}')),
        );
      }
    }
  }

  // 删除本地文件
  Future<void> _deleteLocalFile(File file) async {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('确认删除'),
        content: Text('确定要删除 ${file.path.split('/').last} 吗？'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text('取消'),
          ),
          TextButton(
            onPressed: () async {
              Navigator.pop(context);
              try {
                await file.delete();
                _loadLocalFiles();
                if (mounted) {
                  ScaffoldMessenger.of(context).showSnackBar(
                    SnackBar(content: Text('已删除 ${file.path.split('/').last}')),
                  );
                }
              } catch (e) {
                if (mounted) {
                  ScaffoldMessenger.of(context).showSnackBar(
                    SnackBar(content: Text('删除失败: ${e.toString()}')),
                  );
                }
              }
            },
            child: const Text('删除', style: TextStyle(color: Colors.red)),
          ),
        ],
      ),
    );
  }

  /// 发送本地文件数据到Unity展示
  Future<void> _sendLocalFileToUnity(File file) async {
    if (!_unityReady) {
      _showMotionViewerDialog(filePath: file.path);
      return;
    }

    setState(() {
      _isSendingData = true;
    });

    try {
      final content = await file.readAsString();
      final extension = file.path.split('.').last.toLowerCase();
      
      List<Map<String, dynamic>> postureDataList;
      
      if (extension == 'json') {
        postureDataList = await _parseJsonData(content);
      } else if (extension == 'csv') {
        postureDataList = await _parseCsvData(content);
      } else {
        throw Exception('不支持的文件格式');
      }

      if (postureDataList.isEmpty) {
        throw Exception('文件中没有有效的运动数据');
      }

      final success = await _unityViewerKey.currentState?.sendTrajectoryData(postureDataList);
      
      if (success == true) {
        _showSuccessSnackBar('数据已发送 (${postureDataList.length}条)');
      } else {
        throw Exception('发送失败');
      }
    } catch (e) {
      _showErrorSnackBar('发送失败: $e');
    } finally {
      setState(() {
        _isSendingData = false;
      });
    }
  }

  /// 发送云端文件数据到Unity展示
  Future<void> _sendCloudFileToUnity(Map<String, dynamic> record) async {
    if (!_unityReady) {
      _showMotionViewerDialog(cloudRecord: record);
      return;
    }

    setState(() {
      _isSendingData = true;
    });

    try {
      final id = record['id'].toString();
      final response = await ApiService.downloadFile('/user/records/$id/download');
      
      if (response.statusCode == 200) {
        final content = utf8.decode(response.bodyBytes);
        final fileName = record['original_name'] ?? 'data.json';
        final extension = fileName.split('.').last.toLowerCase();
        
        List<Map<String, dynamic>> postureDataList;
        
        if (extension == 'json') {
          postureDataList = await _parseJsonData(content);
        } else if (extension == 'csv') {
          postureDataList = await _parseCsvData(content);
        } else {
          throw Exception('不支持的文件格式');
        }

        if (postureDataList.isEmpty) {
          throw Exception('没有有效的运动数据');
        }

        final success = await _unityViewerKey.currentState?.sendTrajectoryData(postureDataList);
        
        if (success == true) {
          _showSuccessSnackBar('数据已发送 (${postureDataList.length}条)');
        } else {
          throw Exception('发送失败');
        }
      } else {
        throw Exception('下载失败');
      }
    } catch (e) {
      _showErrorSnackBar('发送失败: $e');
    } finally {
      setState(() {
        _isSendingData = false;
      });
    }
  }

  /// 显示运动展示对话框
  void _showMotionViewerDialog({String? filePath, Map<String, dynamic>? cloudRecord}) {
    showDialog(
      context: context,
      builder: (context) => Dialog(
        insetPadding: const EdgeInsets.all(16),
        child: Container(
          width: double.maxFinite,
          height: 400,
          padding: const EdgeInsets.all(16),
          child: Column(
            children: [
              Row(
                children: [
                  const Text(
                    '3D运动展示',
                    style: TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
                  ),
                  const Spacer(),
                  IconButton(
                    icon: const Icon(Icons.close),
                    onPressed: () => Navigator.pop(context),
                  ),
                ],
              ),
              const SizedBox(height: 16),
              Expanded(
                child: UnityMotionViewer(
                  key: _unityViewerKey,
                  height: double.infinity,
                  width: double.infinity,
                  borderRadius: BorderRadius.circular(12),
                  onUnityReady: () async {
                    if (filePath != null) {
                      await _sendLocalFileToUnity(File(filePath));
                    } else if (cloudRecord != null) {
                      await _sendCloudFileToUnity(cloudRecord);
                    }
                  },
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }

  /// 解析JSON数据
  Future<List<Map<String, dynamic>>> _parseJsonData(String content) async {
    try {
      final data = json.decode(content);
      
      if (data is List) {
        return data.map((item) => _normalizeData(item as Map<String, dynamic>)).toList();
      } else if (data is Map<String, dynamic>) {
        final list = data['data'] ?? data['records'] ?? data['samples'] ?? [data];
        return (list as List).map((item) => _normalizeData(item as Map<String, dynamic>)).toList();
      }
      
      return [];
    } catch (e) {
      return [];
    }
  }

  /// 解析CSV数据
  Future<List<Map<String, dynamic>>> _parseCsvData(String content) async {
    try {
      final lines = content.split('\n');
      if (lines.isEmpty) return [];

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
          final numValue = num.tryParse(value);
          row[headers[j]] = numValue ?? value;
        }
        
        result.add(_normalizeData(row));
      }
      
      return result;
    } catch (e) {
      return [];
    }
  }

  /// 标准化数据格式
  Map<String, dynamic> _normalizeData(Map<String, dynamic> data) {
    if (data.containsKey('t') && data.containsKey('j')) {
      return data;
    }
    
    final timestamp = data['timestamp'] ?? data['t'] ?? data['time'] ?? DateTime.now().millisecondsSinceEpoch;
    
    double? pitch = _tryParseDouble(data['pitch'] ?? data['anglePitch']);
    double? roll = _tryParseDouble(data['roll'] ?? data['angleRoll']);
    double? yaw = _tryParseDouble(data['yaw'] ?? data['angleYaw']);
    
    double? ax = _tryParseDouble(data['accelX'] ?? data['accelX_mg'] ?? data['ax']);
    double? ay = _tryParseDouble(data['accelY'] ?? data['accelY_mg'] ?? data['ay']);
    double? az = _tryParseDouble(data['accelZ'] ?? data['accelZ_mg'] ?? data['az']);
    
    List<double> quaternion = [0, 0, 0, 1];
    if (pitch != null && roll != null && yaw != null) {
      quaternion = _eulerToQuaternion(pitch * 3.14159 / 180.0, roll * 3.14159 / 180.0, yaw * 3.14159 / 180.0);
    }
    
    return {
      't': timestamp is int ? timestamp : (timestamp as num).toInt(),
      'j': [ax ?? 0.0, ay ?? 0.0, az ?? 0.0, quaternion[0], quaternion[1], quaternion[2], quaternion[3], 1.0],
    };
  }

  List<double> _eulerToQuaternion(double pitch, double roll, double yaw) {
    double cy = math.cos(yaw / 2);
    double sy = math.sin(yaw / 2);
    double cp = math.cos(pitch / 2);
    double sp = math.sin(pitch / 2);
    double cr = math.cos(roll / 2);
    double sr = math.sin(roll / 2);

    return [
      sr * cp * cy - cr * sp * sy,
      cr * sp * cy + sr * cp * sy,
      cr * cp * sy - sr * sp * cy,
      cr * cp * cy + sr * sp * sy,
    ];
  }

  double? _tryParseDouble(dynamic value) {
    if (value == null) return null;
    if (value is double) return value;
    if (value is int) return value.toDouble();
    if (value is String) return double.tryParse(value);
    return null;
  }

  void _showSuccessSnackBar(String message) {
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(content: Text(message), backgroundColor: Colors.green),
    );
  }

  void _showErrorSnackBar(String message) {
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(content: Text(message), backgroundColor: Colors.red),
    );
  }

  // 获取文件格式图标
  IconData _getFileFormatIcon(String fileName) {
    if (fileName.endsWith('.csv')) {
      return Icons.description;
    } else if (fileName.endsWith('.json')) {
      return Icons.code;
    } else if (fileName.endsWith('.txt')) {
      return Icons.note;
    }
    return Icons.insert_drive_file;
  }

  // 格式化文件大小
  String _formatFileSize(int bytes) {
    double sizeInKB = bytes / 1024;
    if (sizeInKB < 1024) {
      return '${sizeInKB.toStringAsFixed(1)} KB';
    } else {
      return '${(sizeInKB / 1024).toStringAsFixed(1)} MB';
    }
  }

  // 格式化时间
  String _formatDate(DateTime date) {
    return '${date.year}-${date.month.toString().padLeft(2, '0')}-${date.day.toString().padLeft(2, '0')} ${date.hour.toString().padLeft(2, '0')}:${date.minute.toString().padLeft(2, '0')}';
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('我的运动数据'),
        backgroundColor: Colors.white,
        elevation: 1,
        bottom: TabBar(
          controller: _tabController,
          labelColor: Colors.blue,
          unselectedLabelColor: Colors.grey,
          indicatorColor: Colors.blue,
          tabs: const [
            Tab(text: '本地记录', icon: Icon(Icons.phone_android)),
            Tab(text: '云端同步', icon: Icon(Icons.cloud)),
          ],
        ),
      ),
      body: TabBarView(
        controller: _tabController,
        children: [
          _buildLocalList(),
          _buildCloudList(),
        ],
      ),
    );
  }

  Widget _buildLocalList() {
    if (_isLoadingLocal) return const Center(child: CircularProgressIndicator());
    
    if (_localFiles.isEmpty) {
      return Center(
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            Icon(Icons.folder_off, size: 64, color: Colors.grey[300]),
            const SizedBox(height: 16),
            const Text('暂无本地运动数据'),
          ],
        ),
      );
    }

    return ListView.builder(
      padding: const EdgeInsets.all(10),
      itemCount: _localFiles.length,
      itemBuilder: (context, index) {
        File file = _localFiles[index];
        String fileName = file.path.split('/').last;

        // 选择模式：点击返回文件路径
        if (widget.selectMode) {
          return Card(
            elevation: 2,
            margin: const EdgeInsets.symmetric(vertical: 5),
            child: ListTile(
              leading: Icon(
                _getFileFormatIcon(fileName),
                color: Colors.blue[700],
                size: 30,
              ),
              title: Text(fileName, overflow: TextOverflow.ellipsis),
              subtitle: Text(
                '大小: ${_formatFileSize(file.lengthSync())}\n时间: ${_formatDate(file.lastModifiedSync())}',
                style: const TextStyle(fontSize: 12),
              ),
              trailing: ElevatedButton.icon(
                onPressed: () {
                  // 返回选中的文件路径
                  Navigator.pop(context, {'filePath': file.path, 'fileName': fileName});
                },
                icon: const Icon(Icons.check, size: 18),
                label: const Text('选择'),
                style: ElevatedButton.styleFrom(
                  backgroundColor: const Color(0xfffbc2eb),
                  foregroundColor: Colors.white,
                ),
              ),
            ),
          );
        }

        // 浏览模式：显示完整操作按钮
        return Card(
          elevation: 2,
          margin: const EdgeInsets.symmetric(vertical: 5),
          child: Padding(
            padding: const EdgeInsets.all(8),
            child: Column(
              children: [
                ListTile(
                  leading: Icon(
                    _getFileFormatIcon(fileName),
                    color: Colors.blue[700],
                    size: 30,
                  ),
                  title: Text(fileName, overflow: TextOverflow.ellipsis),
                  subtitle: Text(
                    '大小: ${_formatFileSize(file.lengthSync())}\n时间: ${_formatDate(file.lastModifiedSync())}',
                    style: const TextStyle(fontSize: 12),
                  ),
                ),
                // 操作按钮行
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 8),
                  child: Row(
                    mainAxisAlignment: MainAxisAlignment.end,
                    children: [
                      // 运动展示按钮
                      TextButton.icon(
                        onPressed: _isSendingData 
                            ? null 
                            : () => _sendLocalFileToUnity(file),
                        icon: const Icon(Icons.view_in_ar, size: 18),
                        label: const Text('运动展示'),
                        style: TextButton.styleFrom(
                          foregroundColor: Colors.purple[700],
                        ),
                      ),
                      IconButton(
                        icon: const Icon(Icons.cloud_upload, color: Colors.blue),
                        onPressed: () => _uploadFile(file),
                        tooltip: '上传到云端',
                      ),
                      IconButton(
                        icon: const Icon(Icons.share, color: Colors.green),
                        onPressed: () => _shareFile(file),
                        tooltip: '分享',
                      ),
                      IconButton(
                        icon: const Icon(Icons.delete, color: Colors.red),
                        onPressed: () => _deleteLocalFile(file),
                        tooltip: '删除',
                      ),
                    ],
                  ),
                ),
              ],
            ),
          ),
        );
      },
    );
  }

  Widget _buildCloudList() {
    if (_isLoadingCloud) return const Center(child: CircularProgressIndicator());
    
    if (_cloudFiles.isEmpty) {
      return Center(
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            Icon(Icons.cloud_off, size: 64, color: Colors.grey[300]),
            const SizedBox(height: 16),
            const Text('暂无云端数据'),
            TextButton(
              onPressed: _loadCloudFiles,
              child: const Text('刷新'),
            ),
          ],
        ),
      );
    }

    return RefreshIndicator(
      onRefresh: _loadCloudFiles,
      child: ListView.builder(
        padding: const EdgeInsets.all(10),
        itemCount: _cloudFiles.length,
        itemBuilder: (context, index) {
          final file = _cloudFiles[index];
          return Card(
            elevation: 2,
            margin: const EdgeInsets.symmetric(vertical: 5),
            child: Padding(
              padding: const EdgeInsets.all(8),
              child: Column(
                children: [
                  ListTile(
                    leading: Icon(
                      _getFileFormatIcon(file['original_name'] ?? ''),
                      color: Colors.purple[700],
                      size: 30,
                    ),
                    title: Text(
                      file['original_name'] ?? '未知文件',
                      overflow: TextOverflow.ellipsis,
                    ),
                    subtitle: Text(
                      '大小: ${_formatFileSize(file['file_size'] ?? 0)}\n上传时间: ${_formatDate(DateTime.parse(file['created_at']))}',
                      style: const TextStyle(fontSize: 12),
                    ),
                  ),
                  // 操作按钮行
                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 8),
                    child: Row(
                      mainAxisAlignment: MainAxisAlignment.end,
                      children: [
                        // 运动展示按钮
                        TextButton.icon(
                          onPressed: _isSendingData 
                              ? null 
                              : () => _sendCloudFileToUnity(file),
                          icon: const Icon(Icons.view_in_ar, size: 18),
                          label: const Text('运动展示'),
                          style: TextButton.styleFrom(
                            foregroundColor: Colors.purple[700],
                          ),
                        ),
                        IconButton(
                          icon: const Icon(Icons.download, color: Colors.blue),
                          onPressed: () => _downloadCloudFile(file['id'].toString(), file['original_name'] ?? 'downloaded_file'),
                          tooltip: '下载到本地',
                        ),
                        IconButton(
                          icon: const Icon(Icons.delete_outline, color: Colors.red),
                          onPressed: () => _deleteCloudFile(file['id'].toString()),
                          tooltip: '从云端删除',
                        ),
                      ],
                    ),
                  ),
                ],
              ),
            ),
          );
        },
      ),
    );
  }
}