import 'package:flutter/material.dart';
import 'package:fl_chart/fl_chart.dart';
import 'widgets/ai_chat_fab.dart';
import 'models/sport_model.dart';
import 'services/sports_data_service.dart';
import 'services/api_service.dart';
import 'pages/sport_detail_page.dart';

class HomePage extends StatefulWidget {
  const HomePage({super.key});

  @override
  State<HomePage> createState() => _HomePageState();
}

class _HomePageState extends State<HomePage> {
  // 运动数据 - 从后端API获取
  List<PieChartDataItem> _pieChartData = [];
  Map<String, dynamic>? _weeklyStats;
  bool _isLoadingAnalysis = true;
  String? _analysisError;

  // 推荐运动数据 - 从外部数据源加载
  List<SportModel> recommendedSports = [];
  bool isLoading = true;
  String? errorMessage;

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

  // 默认静态数据（用于兜底）
  final List<SportData> defaultSportsList = [
    SportData('跑步', 35, Colors.blue),
    SportData('游泳', 25, Colors.green),
    SportData('骑行', 20, Colors.orange),
    SportData('瑜伽', 15, Colors.purple),
    SportData('徒步', 5, Colors.grey),
  ];

  @override
  void initState() {
    super.initState();
    _loadSportsData();
    _loadAnalysisData();
  }

  // 加载运动数据
  Future<void> _loadSportsData() async {
    try {
      setState(() {
        isLoading = true;
        errorMessage = null;
      });

      final sportsData = await SportsDataService.instance.getRecommendedSports();
      
      setState(() {
        recommendedSports = sportsData;
        isLoading = false;
      });
    } catch (e) {
      setState(() {
        errorMessage = '加载运动数据失败: $e';
        isLoading = false;
      });
    }
  }

  // 加载运动分析数据
  Future<void> _loadAnalysisData() async {
    try {
      setState(() {
        _isLoadingAnalysis = true;
        _analysisError = null;
      });

      final data = await ApiService.getHomeAnalysis();

      // 解析饼图数据
      final pieData = data['pie_chart_data'] as List? ?? [];
      final List<PieChartDataItem> pieItems = pieData.map((item) {
        return PieChartDataItem(
          type: item['type'] as String,
          typeName: item['type_name'] as String? ?? item['type'],
          percentage: (item['percentage'] as num?)?.toDouble() ?? 0,
          duration: item['duration'] as int? ?? 0,
        );
      }).toList();

      setState(() {
        _pieChartData = pieItems;
        _weeklyStats = data['weekly_stats'] as Map<String, dynamic>?;
        _isLoadingAnalysis = false;
      });
    } catch (e) {
      setState(() {
        _analysisError = e.toString();
        _isLoadingAnalysis = false;
        // 使用默认静态数据作为兜底
        _pieChartData = defaultSportsList.map((s) => PieChartDataItem(
          type: s.name,
          typeName: s.name,
          percentage: s.percentage.toDouble(),
          duration: 0,
        )).toList();
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    return Stack(
      children: [
        SingleChildScrollView(
          child: Padding(
            padding: const EdgeInsets.all(16.0),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                // 标题
                const Text(
                  '运动分析',
                  style: TextStyle(fontSize: 24, fontWeight: FontWeight.bold),
                ),
                const SizedBox(height: 16),
                
                // 饼状图卡片
                Card(
                  elevation: 4,
                  shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
                  child: Padding(
                    padding: const EdgeInsets.all(16.0),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Row(
                          mainAxisAlignment: MainAxisAlignment.spaceBetween,
                          children: [
                            const Text(
                              '运动比例',
                              style: TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
                            ),
                            if (_isLoadingAnalysis)
                              const SizedBox(
                                width: 16,
                                height: 16,
                                child: CircularProgressIndicator(strokeWidth: 2),
                              ),
                          ],
                        ),
                        const SizedBox(height: 8),
                        _buildPieChartContent(),
                      ],
                    ),
                  ),
                ),
                
                // 本周统计卡片
                if (_weeklyStats != null) ...[
                  const SizedBox(height: 16),
                  _buildWeeklyStatsCard(),
                ],
                
                const SizedBox(height: 24),
                
                // 推荐运动标题
                const Text(
                  '推荐运动',
                  style: TextStyle(fontSize: 24, fontWeight: FontWeight.bold),
                ),
                const SizedBox(height: 16),
                
                // 推荐运动卡片列表
                if (isLoading)
                  const Center(
                    child: Padding(
                      padding: EdgeInsets.all(32.0),
                      child: CircularProgressIndicator(),
                    ),
                  )
                else if (errorMessage != null)
                  Card(
                    elevation: 3,
                    margin: const EdgeInsets.only(bottom: 16),
                    shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
                    child: Padding(
                      padding: const EdgeInsets.all(16.0),
                      child: Column(
                        children: [
                          Icon(Icons.error_outline, color: Colors.red, size: 48),
                          const SizedBox(height: 8),
                          Text(
                            errorMessage!,
                            style: const TextStyle(color: Colors.red),
                            textAlign: TextAlign.center,
                          ),
                          const SizedBox(height: 16),
                          ElevatedButton(
                            onPressed: _loadSportsData,
                            child: const Text('重试'),
                          ),
                        ],
                      ),
                    ),
                  )
                else
                  ListView.builder(
                    shrinkWrap: true,
                    physics: const NeverScrollableScrollPhysics(),
                    itemCount: recommendedSports.length,
                    itemBuilder: (context, index) {
                      final sport = recommendedSports[index];
                      return Card(
                        elevation: 3,
                        margin: const EdgeInsets.only(bottom: 16),
                        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
                        child: ListTile(
                          contentPadding: const EdgeInsets.all(16),
                          leading: CircleAvatar(
                            backgroundColor: sport.color.withOpacity(0.2),
                            radius: 28,
                            child: Icon(sport.iconData, color: sport.color, size: 28),
                          ),
                          title: Text(
                            sport.name,
                            style: const TextStyle(fontWeight: FontWeight.bold, fontSize: 18),
                          ),
                          subtitle: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              const SizedBox(height: 8),
                              Text(sport.description),
                              const SizedBox(height: 8),
                              Row(
                                children: [
                                  Icon(Icons.local_fire_department, color: Colors.red[400], size: 16),
                                  const SizedBox(width: 4),
                                  Expanded(child: Text('${sport.calories} 卡路里')),
                                  const SizedBox(width: 16),
                                  Icon(Icons.timer, color: Colors.blue[400], size: 16),
                                  const SizedBox(width: 4),
                                  Expanded(child: Text('${sport.duration} 分钟')),
                                ],
                              ),
                              const SizedBox(height: 8),
                              Row(
                                children: [
                                  Icon(Icons.fitness_center, color: sport.difficultyColor, size: 16),
                                  const SizedBox(width: 4),
                                  Text(
                                    sport.difficulty,
                                    style: TextStyle(
                                      color: sport.difficultyColor,
                                      fontWeight: FontWeight.bold,
                                    ),
                                  ),
                                ],
                              ),
                            ],
                          ),
                          trailing: IconButton(
                            icon: const Icon(Icons.arrow_forward_ios, size: 16),
                            onPressed: () {
                              _navigateToSportDetail(sport);
                            },
                          ),
                        ),
                      );
                    },
                  ),
                const SizedBox(height: 80),
              ],
            ),
          ),
        ),
        Positioned(
          right: 16,
          bottom: 16,
          child: const AiChatFab(),
        ),
      ],
    );
  }

  Widget _buildPieChartContent() {
    if (_isLoadingAnalysis) {
      return const SizedBox(
        height: 200,
        child: Center(
          child: CircularProgressIndicator(),
        ),
      );
    }

    if (_pieChartData.isEmpty) {
      return SizedBox(
        height: 200,
        child: Center(
          child: Column(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              Icon(Icons.fitness_center, size: 48, color: Colors.grey[400]),
              const SizedBox(height: 8),
              Text(
                '暂无运动数据',
                style: TextStyle(color: Colors.grey[600]),
              ),
              const SizedBox(height: 4),
              Text(
                '连接设备开始运动吧',
                style: TextStyle(color: Colors.grey[500], fontSize: 12),
              ),
            ],
          ),
        ),
      );
    }

    return SizedBox(
      height: 200,
      child: Row(
        children: [
          Expanded(
            flex: 3,
            child: PieChart(
              PieChartData(
                sectionsSpace: 2,
                centerSpaceRadius: 40,
                sections: getSections(),
              ),
            ),
          ),
          Expanded(
            flex: 2,
            child: Column(
              mainAxisAlignment: MainAxisAlignment.center,
              crossAxisAlignment: CrossAxisAlignment.start,
              children: _pieChartData.map((data) {
                return Padding(
                  padding: const EdgeInsets.symmetric(vertical: 4.0),
                  child: Row(
                    children: [
                      Container(
                        width: 10,
                        height: 16,
                        color: _activityColors[data.type] ?? Colors.grey,
                      ),
                      const SizedBox(width: 8),
                      Expanded(
                        child: Text(
                          '${data.typeName}: ${data.percentage.toStringAsFixed(1)}%',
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
    );
  }

  Widget _buildWeeklyStatsCard() {
    final stats = _weeklyStats!;
    final totalDuration = stats['total_duration'] as int? ?? 0;
    final totalCalories = stats['total_calories'] as int? ?? 0;
    final activeDays = stats['active_days'] as int? ?? 0;

    return Card(
      elevation: 3,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)),
      child: Padding(
        padding: const EdgeInsets.all(16.0),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Text(
              '本周运动统计',
              style: TextStyle(fontSize: 16, fontWeight: FontWeight.bold),
            ),
            const SizedBox(height: 12),
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceAround,
              children: [
                _buildStatColumn(
                  Icons.timer,
                  _formatDuration(totalDuration),
                  '总时长',
                  Colors.blue,
                ),
                _buildStatColumn(
                  Icons.local_fire_department,
                  '$totalCalories',
                  '卡路里',
                  Colors.orange,
                ),
                _buildStatColumn(
                  Icons.calendar_today,
                  '$activeDays',
                  '运动天数',
                  Colors.green,
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildStatColumn(IconData icon, String value, String label, Color color) {
    return Column(
      children: [
        Icon(icon, color: color, size: 24),
        const SizedBox(height: 4),
        Text(
          value,
          style: const TextStyle(
            fontSize: 18,
            fontWeight: FontWeight.bold,
          ),
        ),
        Text(
          label,
          style: TextStyle(
            fontSize: 12,
            color: Colors.grey[600],
          ),
        ),
      ],
    );
  }

  String _formatDuration(int seconds) {
    if (seconds < 60) {
      return '${seconds}秒';
    } else if (seconds < 3600) {
      final minutes = seconds ~/ 60;
      return '${minutes}分';
    } else {
      final hours = seconds ~/ 3600;
      return '${hours}时';
    }
  }

  void _navigateToSportDetail(SportModel sport) {
    Navigator.push(
      context,
      MaterialPageRoute(
        builder: (context) => SportDetailPage(sport: sport),
      ),
    );
  }

  List<PieChartSectionData> getSections() {
    return _pieChartData.map((data) {
      return PieChartSectionData(
        color: _activityColors[data.type] ?? Colors.grey,
        value: data.percentage,
        title: '${data.percentage.toStringAsFixed(0)}%',
        radius: 60,
        titleStyle: const TextStyle(color: Colors.white, fontWeight: FontWeight.bold, fontSize: 10),
      );
    }).toList();
  }
}

class SportData {
  final String name;
  final int percentage;
  final Color color;

  SportData(this.name, this.percentage, this.color);
}

class PieChartDataItem {
  final String type;
  final String typeName;
  final double percentage;
  final int duration;

  PieChartDataItem({
    required this.type,
    required this.typeName,
    required this.percentage,
    required this.duration,
  });
}