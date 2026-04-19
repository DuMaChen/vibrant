import 'package:flutter/material.dart';
import 'dart:io';
import 'package:path_provider/path_provider.dart';
import 'package:share_plus/share_plus.dart'; 
import 'services/api_service.dart';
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
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 8),
                  child: Row(
                    mainAxisAlignment: MainAxisAlignment.end,
                    children: [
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
                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 8),
                    child: Row(
                      mainAxisAlignment: MainAxisAlignment.end,
                      children: [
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