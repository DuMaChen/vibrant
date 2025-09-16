import 'package:flutter/material.dart';
import 'dart:io';
import 'package:image_picker/image_picker.dart';
import 'package:path_provider/path_provider.dart';
import 'package:share_plus/share_plus.dart'; // 确保已添加share_plus依赖

// 我的运动页面 - 包含数据文件查看和分享功能
class MySportsRecordPage extends StatefulWidget {
  const MySportsRecordPage({super.key});

  @override
  State<MySportsRecordPage> createState() => _MySportsRecordPageState();
}

class _MySportsRecordPageState extends State<MySportsRecordPage> {
  List<File> _recordedFiles = [];
  bool _isLoading = true;
  String? _errorMessage;

  @override
  void initState() {
    super.initState();
    _loadRecordedFiles();
  }

  // 加载所有录制的数据文件
  Future<void> _loadRecordedFiles() async {
    try {
      // 获取应用文档目录
      Directory appDocDir;
      try {
        appDocDir = await getApplicationDocumentsDirectory();
      } catch (e) {
        appDocDir = await getApplicationSupportDirectory();
      }

      // 数据文件目录（与bluetooth_widget中保存路径一致）
      Directory dataDir = Directory('${appDocDir.path}/multisensor_recordings');

      if (await dataDir.exists()) {
        // 查找所有数据文件
        List<FileSystemEntity> entities = await dataDir.list().toList();
        List<File> files = entities.whereType<File>().toList();

        // 按修改时间排序（最新的在前）
        files.sort((a, b) => b.lastModifiedSync().compareTo(a.lastModifiedSync()));

        setState(() {
          _recordedFiles = files;
          _isLoading = false;
        });
      } else {
        setState(() {
          _isLoading = false;
          _errorMessage = "没有找到数据文件目录";
        });
      }
    } catch (e) {
      setState(() {
        _isLoading = false;
        _errorMessage = "加载文件失败: ${e.toString()}";
      });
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

  // 删除文件
  Future<void> _deleteFile(File file) async {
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
                _loadRecordedFiles(); // 重新加载文件列表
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

  // 获取文件大小
  String _getFileSize(File file) {
    int sizeInBytes = file.lengthSync();
    double sizeInKB = sizeInBytes / 1024;
    if (sizeInKB < 1024) {
      return '${sizeInKB.toStringAsFixed(1)} KB';
    } else {
      return '${(sizeInKB / 1024).toStringAsFixed(1)} MB';
    }
  }

  // 获取文件最后修改时间
  String _getLastModifiedTime(File file) {
    DateTime lastModified = file.lastModifiedSync();
    return '${lastModified.year}-${lastModified.month.toString().padLeft(2, '0')}-${lastModified.day.toString().padLeft(2, '0')} ${lastModified.hour.toString().padLeft(2, '0')}:${lastModified.minute.toString().padLeft(2, '0')}';
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('我的运动'),
        backgroundColor: Colors.white,
        elevation: 1,
      ),
      body: _buildBody(),
    );
  }

  Widget _buildBody() {
    if (_isLoading) {
      return const Center(child: CircularProgressIndicator());
    }

    if (_errorMessage != null) {
      return Center(
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            Text(_errorMessage!),
            TextButton(
              onPressed: _loadRecordedFiles,
              child: const Text('重试'),
            ),
          ],
        ),
      );
    }

    if (_recordedFiles.isEmpty) {
      return const Center(
        child: Text('没有找到运动数据文件'),
      );
    }

    return ListView.builder(
      padding: const EdgeInsets.all(10),
      itemCount: _recordedFiles.length,
      itemBuilder: (context, index) {
        File file = _recordedFiles[index];
        String fileName = file.path.split('/').last;

        return Card(
          elevation: 2,
          margin: const EdgeInsets.symmetric(vertical: 5),
          child: ListTile(
            leading: Icon(
              _getFileFormatIcon(fileName),
              color: Colors.blue[700],
              size: 30,
            ),
            title: Text(
              fileName,
              overflow: TextOverflow.ellipsis,
            ),
            subtitle: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              mainAxisSize: MainAxisSize.min,
              children: [
                Text('大小: ${_getFileSize(file)}'),
                Text('修改时间: ${_getLastModifiedTime(file)}'),
              ],
            ),
            trailing: Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                IconButton(
                  icon: const Icon(Icons.share, color: Colors.green),
                  onPressed: () => _shareFile(file),
                ),
                IconButton(
                  icon: const Icon(Icons.delete, color: Colors.red),
                  onPressed: () => _deleteFile(file),
                ),
              ],
            ),
          ),
        );
      },
    );
  }
}
