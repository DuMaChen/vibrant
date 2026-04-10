import 'dart:convert';
import 'dart:io';
import 'dart:math' as math;
import 'package:flutter/material.dart';
import 'package:fl_chart/fl_chart.dart';
import 'package:path_provider/path_provider.dart';
import '../services/api_service.dart';
import '../my_sports_record_page.dart';
import '../widgets/unity_motion_viewer.dart';
import '../services/unity_data_service.dart';

class MySportsAnalysisPage extends StatefulWidget {
  const MySportsAnalysisPage({super.key});

  @override
  State<MySportsAnalysisPage> createState() => _MySportsAnalysisPageState();
}

class _MySportsAnalysisPageState extends State<MySportsAnalysisPage> {
  bool _isLoading = true;
  String? _errorMessage;
  Map<String, dynamic>? _summaryData;
  
  // Unity相关
  final GlobalKey<UnityMotionViewerState> _unityViewerKey = GlobalKey();
  final UnityDataService _unityDataService = UnityDataService();
  bool _unityReady = false;
  String? _selectedFilePath;
  String? _pendingFilePath;  // 待发送的文件路径（Unity未就绪时缓存）
  bool _isSendingData = false;

  // 运动类型颜色映射
  final Map<String, Color> _activityColors = {
    'walking': Colors.blue,
    'running': Colors.green,
    'cycling': Colors.orange,
    'swimming': Colors.cyan,
    'yoga': Colors.purple,
    'upstairs': Colors.red,
    'downstairs': Colors.teal,
    'stepping': Colors.pink,
    'sitting': Colors.grey,
  };

  // 运动类型图标映射
  final Map<String, IconData> _activityIcons = {
    'walking': Icons.directions_walk,
    'running': Icons.directions_run,
    'cycling': Icons.directions_bike,
    'swimming': Icons.pool,
    'yoga': Icons.self_improvement,
    'upstairs': Icons.stairs,
    'downstairs': Icons.stairs_rounded,
    'stepping': Icons.accessibility,
    'sitting': Icons.event_seat,
  };

  @override
  void initState() {
    super.initState();
    _loadAnalysisData();
  }

  @override
  void dispose() {
    _unityDataService.dispose();
    super.dispose();
  }

  Future<void> _loadAnalysisData() async {
    try {
      setState(() {
        _isLoading = true;
        _errorMessage = null;
      });

      final data = await ApiService.getAnalysisSummary();

      setState(() {
        _summaryData = data;
        _isLoading = false;
      });
    } catch (e) {
      setState(() {
        _errorMessage = '加载数据失败: $e';
        _isLoading = false;
      });
    }
  }

  /// 选择本地运动数据文件
  Future<void> _pickMotionDataFile() async {
    // 跳转到运动数据详情页面选择本地数据
    final result = await Navigator.push<Map<String, dynamic>>(
      context,
      MaterialPageRoute(
        builder: (context) => const MySportsRecordPage(selectMode: true),
      ),
    );
    
    // 如果用户选择了文件，发送到Unity
    if (result != null && result['filePath'] != null) {
      final filePath = result['filePath'] as String;
      final fileName = result['fileName'] as String?;
      
      setState(() {
        _selectedFilePath = filePath;
      });
      
      _showSuccessSnackBar('已选择: $fileName');
      await _sendDataToUnity(filePath);
    }
  }

  /// 发送数据到Unity
  Future<void> _sendDataToUnity(String filePath) async {
    if (!_unityReady) {
      // 缓存文件路径，等Unity就绪后自动发送
      setState(() {
        _pendingFilePath = filePath;
      });
      _showSuccessSnackBar('数据已准备，等待Unity初始化...');
      return;
    }

    setState(() {
      _isSendingData = true;
    });

    try {
      // 读取并解析文件
      final file = File(filePath);
      final content = await file.readAsString();
      final extension = filePath.split('.').last.toLowerCase();
      
      List<Map<String, dynamic>> postureDataList;
      
      if (extension == 'json') {
        postureDataList = await _parseJsonMotionData(content);
      } else if (extension == 'csv') {
        postureDataList = await _parseCsvMotionData(content);
      } else {
        throw Exception('不支持的文件格式');
      }

      if (postureDataList.isEmpty) {
        throw Exception('文件中没有有效的运动数据');
      }

      // 发送到Unity
      final success = await _unityViewerKey.currentState?.sendTrajectoryData(postureDataList);
      
      if (success == true) {
        _showSuccessSnackBar('运动数据已发送到3D场景 (${postureDataList.length}条)');
      } else {
        throw Exception('发送数据失败');
      }
    } catch (e) {
      _showErrorSnackBar('发送数据失败: $e');
    } finally {
      setState(() {
        _isSendingData = false;
      });
    }
  }

  /// 解析JSON运动数据
  Future<List<Map<String, dynamic>>> _parseJsonMotionData(String content) async {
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
      debugPrint('解析JSON失败: $e');
      return [];
    }
  }

  /// 解析CSV运动数据
  Future<List<Map<String, dynamic>>> _parseCsvMotionData(String content) async {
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
      debugPrint('解析CSV失败: $e');
      return [];
    }
  }

  /// 标准化数据格式为Unity期望的格式
  Map<String, dynamic> _normalizeData(Map<String, dynamic> data) {
    // 如果已经是标准格式
    if (data.containsKey('t') && data.containsKey('j')) {
      return data;
    }
    
    // 提取时间戳
    final timestamp = data['timestamp'] ?? data['t'] ?? data['time'] ?? DateTime.now().millisecondsSinceEpoch;
    
    // 提取角度数据
    double? pitch = _tryParseDouble(data['pitch'] ?? data['anglePitch'] ?? data['Pitch']);
    double? roll = _tryParseDouble(data['roll'] ?? data['angleRoll'] ?? data['Roll']);
    double? yaw = _tryParseDouble(data['yaw'] ?? data['angleYaw'] ?? data['Yaw']);
    
    // 提取加速度
    double? ax = _tryParseDouble(data['accelX'] ?? data['accelX_mg'] ?? data['ax']);
    double? ay = _tryParseDouble(data['accelY'] ?? data['accelY_mg'] ?? data['ay']);
    double? az = _tryParseDouble(data['accelZ'] ?? data['accelZ_mg'] ?? data['az']);
    
    // 计算四元数
    List<double> quaternion = [0, 0, 0, 1];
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
        ax ?? 0.0, ay ?? 0.0, az ?? 0.0,
        quaternion[0], quaternion[1], quaternion[2], quaternion[3],
        1.0,
      ],
    };
  }

  /// 欧拉角转四元数
  List<double> _eulerToQuaternion(double pitch, double roll, double yaw) {
    double cy = math.cos(yaw / 2);
    double sy = math.sin(yaw / 2);
    double cp = math.cos(pitch / 2);
    double sp = math.sin(pitch / 2);
    double cr = math.cos(roll / 2);
    double sr = math.sin(roll / 2);

    double qw = cr * cp * cy + sr * sp * sy;
    double qx = sr * cp * cy - cr * sp * sy;
    double qy = cr * sp * cy + sr * cp * sy;
    double qz = cr * cp * sy - sr * sp * cy;

    return [qx, qy, qz, qw];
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
      SnackBar(
        content: Row(
          children: [
            const Icon(Icons.check_circle, color: Colors.white),
            const SizedBox(width: 8),
            Expanded(child: Text(message)),
          ],
        ),
        backgroundColor: Colors.green,
        behavior: SnackBarBehavior.floating,
      ),
    );
  }

  void _showErrorSnackBar(String message) {
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(
        content: Row(
          children: [
            const Icon(Icons.error, color: Colors.white),
            const SizedBox(width: 8),
            Expanded(child: Text(message)),
          ],
        ),
        backgroundColor: Colors.red,
        behavior: SnackBarBehavior.floating,
      ),
    );
  }

  /// 从云端记录加载数据并发送到Unity
  Future<void> _loadAndSendFromCloudRecord(Map<String, dynamic> record) async {
    if (!_unityReady) {
      _showErrorSnackBar('Unity尚未就绪，请稍后重试');
      return;
    }

    setState(() {
      _isSendingData = true;
    });

    try {
      // 下载云端数据
      final id = record['id'].toString();
      final fileName = record['original_name'] ?? 'motion_data.json';
      
      final response = await ApiService.downloadFile('/user/records/$id/download');
      
      if (response.statusCode == 200) {
        // 保存到临时文件
        Directory tempDir = await getTemporaryDirectory();
        final tempFile = File('${tempDir.path}/$fileName');
        await tempFile.writeAsBytes(response.bodyBytes);
        
        // 发送到Unity
        await _sendDataToUnity(tempFile.path);
        
        // 清理临时文件
        await tempFile.delete();
      } else {
        throw Exception('下载失败，状态码: ${response.statusCode}');
      }
    } catch (e) {
      _showErrorSnackBar('加载数据失败: $e');
    } finally {
      setState(() {
        _isSendingData = false;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('我的运动'),
        flexibleSpace: Container(
          decoration: const BoxDecoration(
            gradient: LinearGradient(
              begin: Alignment.centerLeft,
              end: Alignment.centerRight,
              colors: [
                Color(0xfffbc2eb),
                Color(0xFFa6c1ee),
              ],
              stops: [0.0, 1.0],
            ),
          ),
        ),
        actions: [
          TextButton.icon(
            onPressed: () {
              Navigator.push(
                context,
                MaterialPageRoute(
                  builder: (context) => const MySportsRecordPage(),
                ),
              );
            },
            icon: const Icon(Icons.list_alt, color: Colors.white),
            label: const Text(
              '查看运动数据详情',
              style: TextStyle(color: Colors.white),
            ),
          ),
        ],
      ),
      body: _buildBody(),
    );
  }

  Widget _buildBody() {
    if (_isLoading) {
      return const Center(
        child: CircularProgressIndicator(),
      );
    }

    if (_errorMessage != null) {
      return Center(
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            const Icon(Icons.error_outline, size: 48, color: Colors.red),
            const SizedBox(height: 16),
            Text(_errorMessage!, textAlign: TextAlign.center),
            const SizedBox(height: 16),
            ElevatedButton(
              onPressed: _loadAnalysisData,
              child: const Text('重试'),
            ),
          ],
        ),
      );
    }

    final totalRecords = _summaryData?['total_records'] ?? 0;
    if (totalRecords == 0) {
      return _buildEmptyState();
    }

    return RefreshIndicator(
      onRefresh: _loadAnalysisData,
      child: SingleChildScrollView(
        physics: const AlwaysScrollableScrollPhysics(),
        child: Padding(
          padding: const EdgeInsets.all(16.0),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              // Unity 3D展示区域（新增）
              _buildUnitySection(),
              const SizedBox(height: 20),

              // 顶部统计卡片
              _buildSummaryCard(),
              const SizedBox(height: 20),

              // 饼图
              _buildPieChartCard(),
              const SizedBox(height: 20),

              // 各运动类型详情
              const Text(
                '运动类型详情',
                style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold),
              ),
              const SizedBox(height: 12),
              _buildActivityCards(),
              const SizedBox(height: 80),
            ],
          ),
        ),
      ),
    );
  }

  /// 构建Unity 3D展示区域
  Widget _buildUnitySection() {
    return Card(
      elevation: 4,
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(16),
      ),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            // 标题栏
            Row(
              children: [
                Container(
                  padding: const EdgeInsets.all(8),
                  decoration: BoxDecoration(
                    gradient: const LinearGradient(
                      colors: [Color(0xfffbc2eb), Color(0xFFa6c1ee)],
                    ),
                    borderRadius: BorderRadius.circular(8),
                  ),
                  child: const Icon(
                    Icons.view_in_ar,
                    color: Colors.white,
                    size: 20,
                  ),
                ),
                const SizedBox(width: 12),
                const Expanded(
                  child: Text(
                    '3D运动展示',
                    style: TextStyle(
                      fontSize: 18,
                      fontWeight: FontWeight.bold,
                    ),
                  ),
                ),
                // 选择数据按钮
                ElevatedButton.icon(
                  onPressed: _isSendingData ? null : _pickMotionDataFile,
                  icon: _isSendingData 
                      ? const SizedBox(
                          width: 16,
                          height: 16,
                          child: CircularProgressIndicator(strokeWidth: 2),
                        )
                      : const Icon(Icons.folder_open),
                  label: Text(_isSendingData ? '发送中...' : '选择数据'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: const Color(0xfffbc2eb),
                    foregroundColor: Colors.white,
                    shape: RoundedRectangleBorder(
                      borderRadius: BorderRadius.circular(8),
                    ),
                  ),
                ),
              ],
            ),
            const SizedBox(height: 16),
            
            // Unity容器
            UnityMotionViewer(
              key: _unityViewerKey,
              height: 220,
              borderRadius: BorderRadius.circular(12),
              showControls: true,
              onUnityReady: () {
                setState(() {
                  _unityReady = true;
                });
                debugPrint('Unity就绪');
                // 如果有待发送的数据，立即发送
                if (_pendingFilePath != null) {
                  final path = _pendingFilePath!;
                  _pendingFilePath = null;
                  _sendDataToUnity(path);
                }
              },
              onUnityMessage: (message) {
                debugPrint('Unity消息: $message');
              },
              onError: (error) {
                debugPrint('Unity错误: $error');
                _showErrorSnackBar('Unity加载错误: $error');
              },
            ),
            
            // 选中文件信息
            if (_selectedFilePath != null) ...[
              const SizedBox(height: 12),
              Container(
                padding: const EdgeInsets.all(8),
                decoration: BoxDecoration(
                  color: Colors.grey[100],
                  borderRadius: BorderRadius.circular(8),
                ),
                child: Row(
                  children: [
                    const Icon(Icons.insert_drive_file, size: 16, color: Colors.grey),
                    const SizedBox(width: 8),
                    Expanded(
                      child: Text(
                        _selectedFilePath!.split('/').last.split('\\').last,
                        style: const TextStyle(fontSize: 12),
                        overflow: TextOverflow.ellipsis,
                      ),
                    ),
                    if (_unityReady)
                      TextButton(
                        onPressed: _isSendingData 
                            ? null 
                            : () => _sendDataToUnity(_selectedFilePath!),
                        child: const Text('重新发送'),
                      ),
                  ],
                ),
              ),
            ],
            
            // 提示信息
            const SizedBox(height: 8),
            Text(
              '提示: 选择本地运动数据文件(JSON/CSV)以在3D场景中展示运动轨迹',
              style: TextStyle(
                fontSize: 12,
                color: Colors.grey[600],
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildEmptyState() {
    return Center(
      child: Column(
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          Icon(
            Icons.fitness_center,
            size: 80,
            color: Colors.grey[400],
          ),
          const SizedBox(height: 16),
          Text(
            '暂无运动数据',
            style: TextStyle(
              fontSize: 20,
              color: Colors.grey[600],
            ),
          ),
          const SizedBox(height: 8),
          Text(
            '上传运动数据后将显示分析结果',
            style: TextStyle(
              fontSize: 16,
              color: Colors.grey[500],
            ),
          ),
        ],
      ),
    );
  }

  Widget _buildSummaryCard() {
    final totalRecords = _summaryData?['total_records'] ?? 0;
    final totalDuration = _summaryData?['total_duration_seconds'] ?? 0;
    final totalCalories = _summaryData?['total_calories'] ?? 0;

    return Container(
      width: double.infinity,
      padding: const EdgeInsets.all(20),
      decoration: BoxDecoration(
        gradient: const LinearGradient(
          begin: Alignment.topLeft,
          end: Alignment.bottomRight,
          colors: [
            Color(0xfffbc2eb),
            Color(0xFFa6c1ee),
          ],
        ),
        borderRadius: BorderRadius.circular(16),
        boxShadow: [
          BoxShadow(
            color: Colors.pink.withOpacity(0.3),
            spreadRadius: 2,
            blurRadius: 8,
            offset: const Offset(0, 4),
          ),
        ],
      ),
      child: Column(
        children: [
          const Text(
            '运动总览',
            style: TextStyle(
              fontSize: 20,
              fontWeight: FontWeight.bold,
              color: Colors.white,
            ),
          ),
          const SizedBox(height: 20),
          Row(
            mainAxisAlignment: MainAxisAlignment.spaceEvenly,
            children: [
              _buildStatItem(
                Icons.event_note,
                '$totalRecords',
                '运动次数',
              ),
              _buildStatItem(
                Icons.timer,
                _formatDuration(totalDuration),
                '总时长',
              ),
              _buildStatItem(
                Icons.local_fire_department,
                '$totalCalories',
                '消耗卡路里',
              ),
            ],
          ),
        ],
      ),
    );
  }

  Widget _buildStatItem(IconData icon, String value, String label) {
    return Column(
      children: [
        Icon(icon, color: Colors.white, size: 28),
        const SizedBox(height: 8),
        Text(
          value,
          style: const TextStyle(
            fontSize: 24,
            fontWeight: FontWeight.bold,
            color: Colors.white,
          ),
        ),
        const SizedBox(height: 4),
        Text(
          label,
          style: const TextStyle(
            fontSize: 12,
            color: Colors.white70,
          ),
        ),
      ],
    );
  }

  Widget _buildPieChartCard() {
    final summary = _summaryData?['summary'] as List? ?? [];
    if (summary.isEmpty) {
      return const SizedBox.shrink();
    }

    int totalDuration = 0;
    for (var item in summary) {
      totalDuration += (item['total_duration_seconds'] as int?) ?? 0;
    }

    return Card(
      elevation: 4,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: Padding(
        padding: const EdgeInsets.all(16.0),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Text(
              '运动类型分布',
              style: TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
            ),
            const SizedBox(height: 16),
            SizedBox(
              height: 200,
              child: Row(
                children: [
                  Expanded(
                    flex: 3,
                    child: PieChart(
                      PieChartData(
                        sectionsSpace: 2,
                        centerSpaceRadius: 40,
                        sections: _buildPieChartSections(summary, totalDuration),
                      ),
                    ),
                  ),
                  Expanded(
                    flex: 2,
                    child: Column(
                      mainAxisAlignment: MainAxisAlignment.center,
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: summary.map<Widget>((item) {
                        final type = item['activity_type'] as String;
                        final typeName = item['activity_name'] as String? ?? type;
                        final duration = item['total_duration_seconds'] as int? ?? 0;
                        final percentage = totalDuration > 0
                            ? ((duration / totalDuration) * 100).toStringAsFixed(1)
                            : '0';
                        return Padding(
                          padding: const EdgeInsets.symmetric(vertical: 4.0),
                          child: Row(
                            children: [
                              Container(
                                width: 12,
                                height: 12,
                                decoration: BoxDecoration(
                                  color: _activityColors[type] ?? Colors.grey,
                                  shape: BoxShape.circle,
                                ),
                              ),
                              const SizedBox(width: 8),
                              Expanded(
                                child: Text(
                                  '$typeName: $percentage%',
                                  style: const TextStyle(fontSize: 12),
                                  overflow: TextOverflow.ellipsis,
                                ),
                              ),
                            ],
                          ),
                        );
                      }).toList(),
                    ),
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }

  List<PieChartSectionData> _buildPieChartSections(List summary, int totalDuration) {
    return summary.map((item) {
      final type = item['activity_type'] as String;
      final duration = item['total_duration_seconds'] as int? ?? 0;
      final percentage = totalDuration > 0 ? (duration / totalDuration) * 100 : 0;

      return PieChartSectionData(
        color: _activityColors[type] ?? Colors.grey,
        value: duration.toDouble(),
        title: '${percentage.toStringAsFixed(0)}%',
        radius: 50,
        titleStyle: const TextStyle(
          color: Colors.white,
          fontWeight: FontWeight.bold,
          fontSize: 10,
        ),
      );
    }).toList();
  }

  Widget _buildActivityCards() {
    final summary = _summaryData?['summary'] as List? ?? [];
    if (summary.isEmpty) {
      return const Center(
        child: Text('暂无运动类型数据'),
      );
    }

    return Column(
      children: summary.map<Widget>((item) {
        final type = item['activity_type'] as String;
        final typeName = item['activity_name'] as String? ?? type;
        final count = item['total_count'] as int? ?? 0;
        final duration = item['total_duration_seconds'] as int? ?? 0;
        final calories = item['total_calories'] as int? ?? 0;
        final samples = item['total_samples'] as int? ?? 0;

        return Card(
          elevation: 3,
          margin: const EdgeInsets.only(bottom: 12),
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)),
          child: ListTile(
            contentPadding: const EdgeInsets.all(16),
            leading: Container(
              width: 56,
              height: 56,
              decoration: BoxDecoration(
                color: (_activityColors[type] ?? Colors.grey).withOpacity(0.2),
                borderRadius: BorderRadius.circular(12),
              ),
              child: Icon(
                _activityIcons[type] ?? Icons.fitness_center,
                color: _activityColors[type] ?? Colors.grey,
                size: 28,
              ),
            ),
            title: Text(
              typeName,
              style: const TextStyle(
                fontWeight: FontWeight.bold,
                fontSize: 18,
              ),
            ),
            subtitle: Padding(
              padding: const EdgeInsets.only(top: 8.0),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Row(
                    children: [
                      Icon(Icons.event, size: 16, color: Colors.grey[600]),
                      const SizedBox(width: 4),
                      Text('$count 次'),
                      const SizedBox(width: 16),
                      Icon(Icons.timer, size: 16, color: Colors.grey[600]),
                      const SizedBox(width: 4),
                      Text(_formatDuration(duration)),
                    ],
                  ),
                  const SizedBox(height: 4),
                  Row(
                    children: [
                      Icon(Icons.local_fire_department, size: 16, color: Colors.orange),
                      const SizedBox(width: 4),
                      Text('$calories 卡路里'),
                      const SizedBox(width: 16),
                      Icon(Icons.scatter_plot, size: 16, color: Colors.grey[600]),
                      const SizedBox(width: 4),
                      Text('$samples 条数据'),
                    ],
                  ),
                ],
              ),
            ),
            trailing: _buildActivityActions(item),
          ),
        );
      }).toList(),
    );
  }

  /// 构建运动类型的操作按钮
  Widget _buildActivityActions(Map<String, dynamic> item) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        // 运动展示按钮
        IconButton(
          icon: Container(
            padding: const EdgeInsets.all(6),
            decoration: BoxDecoration(
              gradient: const LinearGradient(
                colors: [Color(0xfffbc2eb), Color(0xFFa6c1ee)],
              ),
              borderRadius: BorderRadius.circular(8),
            ),
            child: const Icon(Icons.view_in_ar, color: Colors.white, size: 18),
          ),
          tooltip: '运动展示',
          onPressed: _isSendingData 
              ? null 
              : () => _showMotionDataOptions(item),
        ),
      ],
    );
  }

  /// 显示运动数据选项
  void _showMotionDataOptions(Map<String, dynamic> item) {
    showModalBottomSheet(
      context: context,
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.vertical(top: Radius.circular(16)),
      ),
      builder: (context) => SafeArea(
        child: Padding(
          padding: const EdgeInsets.all(16),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              Text(
                '运动展示选项',
                style: const TextStyle(
                  fontSize: 18,
                  fontWeight: FontWeight.bold,
                ),
              ),
              const SizedBox(height: 16),
              ListTile(
                leading: Container(
                  padding: const EdgeInsets.all(8),
                  decoration: BoxDecoration(
                    color: Colors.blue.withOpacity(0.1),
                    borderRadius: BorderRadius.circular(8),
                  ),
                  child: const Icon(Icons.cloud_download, color: Colors.blue),
                ),
                title: const Text('从云端数据展示'),
                subtitle: const Text('下载并展示此类型的运动数据'),
                onTap: () {
                  Navigator.pop(context);
                  _showCloudRecordsForType(item['activity_type']);
                },
              ),
              ListTile(
                leading: Container(
                  padding: const EdgeInsets.all(8),
                  decoration: BoxDecoration(
                    color: Colors.green.withOpacity(0.1),
                    borderRadius: BorderRadius.circular(8),
                  ),
                  child: const Icon(Icons.folder_open, color: Colors.green),
                ),
                title: const Text('选择本地数据'),
                subtitle: const Text('从本地选择运动数据文件'),
                onTap: () {
                  Navigator.pop(context);
                  _pickMotionDataFile();
                },
              ),
            ],
          ),
        ),
      ),
    );
  }

  /// 显示指定类型的云端记录
  Future<void> _showCloudRecordsForType(String? activityType) async {
    if (!_unityReady) {
      _showErrorSnackBar('Unity尚未就绪，请稍后重试');
      return;
    }

    showModalBottomSheet(
      context: context,
      isScrollControlled: true,
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.vertical(top: Radius.circular(16)),
      ),
      builder: (context) => DraggableScrollableSheet(
        initialChildSize: 0.5,
        minChildSize: 0.3,
        maxChildSize: 0.8,
        expand: false,
        builder: (context, scrollController) => _CloudRecordsSheet(
          activityType: activityType,
          scrollController: scrollController,
          onSelectRecord: (record) {
            Navigator.pop(context);
            _loadAndSendFromCloudRecord(record);
          },
        ),
      ),
    );
  }

  String _formatDuration(int seconds) {
    if (seconds < 60) {
      return '${seconds}秒';
    } else if (seconds < 3600) {
      final minutes = seconds ~/ 60;
      return '${minutes}分钟';
    } else {
      final hours = seconds ~/ 3600;
      final minutes = (seconds % 3600) ~/ 60;
      return '${hours}小时${minutes}分钟';
    }
  }
}

/// 云端记录选择Sheet
class _CloudRecordsSheet extends StatefulWidget {
  final String? activityType;
  final ScrollController scrollController;
  final void Function(Map<String, dynamic>) onSelectRecord;

  const _CloudRecordsSheet({
    this.activityType,
    required this.scrollController,
    required this.onSelectRecord,
  });

  @override
  State<_CloudRecordsSheet> createState() => _CloudRecordsSheetState();
}

class _CloudRecordsSheetState extends State<_CloudRecordsSheet> {
  List<Map<String, dynamic>> _records = [];
  bool _isLoading = true;
  String? _error;

  @override
  void initState() {
    super.initState();
    _loadRecords();
  }

  Future<void> _loadRecords() async {
    try {
      final response = await ApiService.get('/user/records');
      setState(() {
        _records = List<Map<String, dynamic>>.from(response ?? []);
        _isLoading = false;
      });
    } catch (e) {
      setState(() {
        _error = '加载失败: $e';
        _isLoading = false;
      });
    }
  }

  IconData _getFileIcon(String? fileName) {
    if (fileName == null) return Icons.insert_drive_file;
    if (fileName.endsWith('.csv')) return Icons.description;
    if (fileName.endsWith('.json')) return Icons.code;
    return Icons.insert_drive_file;
  }

  String _formatFileSize(int? bytes) {
    if (bytes == null || bytes == 0) return '0 B';
    if (bytes < 1024) return '$bytes B';
    if (bytes < 1024 * 1024) return '${(bytes / 1024).toStringAsFixed(1)} KB';
    return '${(bytes / 1024 / 1024).toStringAsFixed(1)} MB';
  }

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.all(16),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Center(
            child: Container(
              width: 40,
              height: 4,
              decoration: BoxDecoration(
                color: Colors.grey[300],
                borderRadius: BorderRadius.circular(2),
              ),
            ),
          ),
          const SizedBox(height: 16),
          Text(
            widget.activityType != null 
                ? '选择${widget.activityType}数据' 
                : '选择运动数据',
            style: const TextStyle(
              fontSize: 18,
              fontWeight: FontWeight.bold,
            ),
          ),
          const SizedBox(height: 16),
          Expanded(
            child: _buildContent(),
          ),
        ],
      ),
    );
  }

  Widget _buildContent() {
    if (_isLoading) {
      return const Center(child: CircularProgressIndicator());
    }

    if (_error != null) {
      return Center(
        child: Column(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            Text(_error!),
            const SizedBox(height: 16),
            ElevatedButton(
              onPressed: _loadRecords,
              child: const Text('重试'),
            ),
          ],
        ),
      );
    }

    if (_records.isEmpty) {
      return const Center(
        child: Text('暂无云端数据'),
      );
    }

    return ListView.builder(
      controller: widget.scrollController,
      itemCount: _records.length,
      itemBuilder: (context, index) {
        final record = _records[index];
        final fileName = record['original_name'] ?? '未知文件';
        final fileSize = record['file_size'] ?? 0;
        final createdAt = record['created_at'];
        
        return Card(
          margin: const EdgeInsets.only(bottom: 8),
          child: ListTile(
            leading: Icon(
              _getFileIcon(fileName),
              color: Colors.purple[700],
            ),
            title: Text(
              fileName,
              overflow: TextOverflow.ellipsis,
            ),
            subtitle: Text(
              '${_formatFileSize(fileSize)} · $createdAt',
              style: const TextStyle(fontSize: 12),
            ),
            trailing: ElevatedButton.icon(
              onPressed: () => widget.onSelectRecord(record),
              icon: const Icon(Icons.view_in_ar, size: 18),
              label: const Text('展示'),
              style: ElevatedButton.styleFrom(
                backgroundColor: const Color(0xfffbc2eb),
                foregroundColor: Colors.white,
              ),
            ),
          ),
        );
      },
    );
  }
}