import 'package:flutter/material.dart';
import 'package:fl_chart/fl_chart.dart';
import '../services/api_service.dart';
import '../my_sports_record_page.dart';

class MySportsAnalysisPage extends StatefulWidget {
  const MySportsAnalysisPage({super.key});

  @override
  State<MySportsAnalysisPage> createState() => _MySportsAnalysisPageState();
}

class _MySportsAnalysisPageState extends State<MySportsAnalysisPage> {
  bool _isLoading = true;
  String? _errorMessage;
  Map<String, dynamic>? _summaryData;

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

    // 检查是否有数据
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

    // 计算总时长用于百分比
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
                  // 饼图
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
                  // 图例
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
          ),
        );
      }).toList(),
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
