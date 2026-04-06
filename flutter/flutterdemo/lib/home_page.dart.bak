import 'package:flutter/material.dart';
import 'package:fl_chart/fl_chart.dart';
import 'widgets/ai_chat_fab.dart';
import 'models/sport_model.dart';
import 'services/sports_data_service.dart';
import 'pages/sport_detail_page.dart';

class HomePage extends StatefulWidget {
  const HomePage({super.key});

  @override
  State<HomePage> createState() => _HomePageState();
}

class _HomePageState extends State<HomePage> {
  // 运动数据
  final List<SportData> sportsList = [
    SportData('跑步', 35, Colors.blue),
    SportData('游泳', 25, Colors.green),
    SportData('骑行', 20, Colors.orange),
    SportData('瑜伽', 15, Colors.purple),
    SportData('徒步', 5, Colors.grey),
  ];

  // 推荐运动数据 - 从外部数据源加载
  List<SportModel> recommendedSports = [];
  bool isLoading = true;
  String? errorMessage;

  @override
  void initState() {
    super.initState();
    _loadSportsData();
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
                        const Text(
                          '运动比例',
                          style: TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
                        ),
                        const SizedBox(height: 8),
                        SizedBox(
                          height: 200,
                          child: Row(
                            children: [
                              // 饼状图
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
                              // 图例
                              Expanded(
                                flex: 2,
                                child: Column(
                                  mainAxisAlignment: MainAxisAlignment.center,
                                  crossAxisAlignment: CrossAxisAlignment.start,
                                  children: sportsList
                                      .map((data) => Padding(
                                            padding: const EdgeInsets.symmetric(vertical: 4.0),
                                            child: Row(
                                              children: [
                                                Container(
                                                  width: 10,
                                                  height: 16,
                                                  color: data.color,
                                                ),
                                                const SizedBox(width: 8),
                                                Text('${data.name}: ${data.percentage}%'),
                                              ],
                                            ),
                                          ))
                                      .toList(),
                                ),
                              ),
                            ],
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                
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
                              // 导航到详情页面
                              _navigateToSportDetail(sport);
                            },
                          ),
                        ),
                      );
                    },
                  ),
                // 添加底部间距，避免被悬浮按钮遮挡
                const SizedBox(height: 80),
              ],
            ),
          ),
        ),
        // AI对话悬浮按钮
        Positioned(
          right: 16,
          bottom: 16,
          child: const AiChatFab(),
        ),
      ],
    );
  }

  // 导航到运动详情页面
  void _navigateToSportDetail(SportModel sport) {
    Navigator.push(
      context,
      MaterialPageRoute(
        builder: (context) => SportDetailPage(sport: sport),
      ),
    );
  }

  // 生成饼图数据
  List<PieChartSectionData> getSections() {
    return sportsList.map((data) {
      return PieChartSectionData(
        color: data.color,
        value: data.percentage.toDouble(),
        title: '${data.percentage}%',
        radius: 60,
        titleStyle: const TextStyle(color: Colors.white, fontWeight: FontWeight.bold),
      );
    }).toList();
  }
}

// 运动数据模型（用于饼图）
class SportData {
  final String name;
  final int percentage;
  final Color color;

  SportData(this.name, this.percentage, this.color);
}