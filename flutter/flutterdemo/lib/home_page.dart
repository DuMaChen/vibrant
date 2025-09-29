import 'package:flutter/material.dart';
import 'package:fl_chart/fl_chart.dart';
import 'widgets/ai_chat_fab.dart';

class HomePage extends StatefulWidget {
  const HomePage({super.key});

  @override
  State<HomePage> createState() => _HomePageState();
}

class _HomePageState extends State<HomePage> {
  // 运动数据
  final List<SportData> sportsList = [
    SportData('运动名称', 35, Colors.blue),
    SportData('运动名称', 25, Colors.green),
    SportData('运动名称', 20, Colors.orange),
    SportData('运动名称', 15, Colors.purple),
    SportData('运动名称', 5, Colors.grey),
  ];

  // 推荐运动数据
  final List<RecommendedSport> recommendedSports = [
    RecommendedSport(
      name: '跑步',
      description: '运动作用',
      icon: Icons.directions_run,
      color: Colors.blue,
      calories: 300,
      duration: 30,
    ),
    RecommendedSport(
      name: '游泳',
      description: '运动作用',
      icon: Icons.pool,
      color: Colors.green,
      calories: 400,
      duration: 45,
    ),
    RecommendedSport(
      name: '骑行',
      description: '运动作用',
      icon: Icons.directions_bike,
      color: Colors.orange,
      calories: 500,
      duration: 60,
    ),
    RecommendedSport(
      name: '健身',
      description: '运动作用',
      icon: Icons.fitness_center,
      color: Colors.purple,
      calories: 350,
      duration: 50,
    ),
  ];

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
                          child: Icon(sport.icon, color: sport.color, size: 28),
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
                          ],
                        ),
                        trailing: IconButton(
                          icon: const Icon(Icons.arrow_forward_ios, size: 16),
                          onPressed: () {
                            // 点击查看详情
                            ScaffoldMessenger.of(context).showSnackBar(
                              SnackBar(content: Text('查看${sport.name}详情')),
                            );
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

// 运动数据模型
class SportData {
  final String name;
  final int percentage;
  final Color color;

  SportData(this.name, this.percentage, this.color);
}

// 推荐运动数据模型
class RecommendedSport {
  final String name;
  final String description;
  final IconData icon;
  final Color color;
  final int calories;
  final int duration;

  RecommendedSport({
    required this.name,
    required this.description,
    required this.icon,
    required this.color,
    required this.calories,
    required this.duration,
  });
}