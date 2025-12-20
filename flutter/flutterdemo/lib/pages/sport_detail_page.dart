import 'package:flutter/material.dart';
import '../models/sport_model.dart';
import '../services/user_data_service.dart';

class SportDetailPage extends StatelessWidget {
  final SportModel sport;

  const SportDetailPage({
    super.key,
    required this.sport,
  });

  @override
  Widget build(BuildContext context) {
    final screenWidth = MediaQuery.of(context).size.width;
    final isWideScreen = screenWidth > 800;

    return Scaffold(
      appBar: AppBar(
        title: Text(sport.name),
        backgroundColor: sport.color.withOpacity(0.1),
        foregroundColor: sport.color,
        elevation: 0,
      ),
      body: SingleChildScrollView(
        child: Column(
          children: [
            // 头部信息卡片
            _buildHeaderCard(context, isWideScreen),
            
            // 主要内容区域
            Padding(
              padding: const EdgeInsets.all(16.0),
              child: isWideScreen 
                ? _buildWideScreenLayout(context)
                : _buildNarrowScreenLayout(context),
            ),
          ],
        ),
      ),
    );
  }

  // 构建头部信息卡片
  Widget _buildHeaderCard(BuildContext context, bool isWideScreen) {
    return Container(
      width: double.infinity,
      decoration: BoxDecoration(
        gradient: LinearGradient(
          begin: Alignment.topLeft,
          end: Alignment.bottomRight,
          colors: [
            sport.color.withOpacity(0.1),
            sport.color.withOpacity(0.05),
          ],
        ),
      ),
      child: Padding(
        padding: const EdgeInsets.all(24.0),
        child: Column(
          children: [
            // 运动图标
            Container(
              width: 80,
              height: 80,
              decoration: BoxDecoration(
                color: sport.color.withOpacity(0.2),
                borderRadius: BorderRadius.circular(40),
              ),
              child: Icon(
                sport.iconData,
                size: 40,
                color: sport.color,
              ),
            ),
            const SizedBox(height: 16),
            
            // 运动名称
            Text(
              sport.name,
              style: TextStyle(
                fontSize: 28,
                fontWeight: FontWeight.bold,
                color: sport.color,
              ),
            ),
            const SizedBox(height: 8),
            
            // 运动描述
            Text(
              sport.description,
              style: const TextStyle(
                fontSize: 16,
                color: Colors.grey,
              ),
              textAlign: TextAlign.center,
            ),
            const SizedBox(height: 24),
            
            // 基本信息行
            isWideScreen 
              ? _buildInfoRowWide(context)
              : _buildInfoRowNarrow(context),
          ],
        ),
      ),
    );
  }

  // 宽屏信息行
  Widget _buildInfoRowWide(BuildContext context) {
    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceEvenly,
      children: [
        _buildInfoItem(Icons.local_fire_department, '${sport.calories} 卡路里', Colors.red),
        _buildInfoItem(Icons.timer, '${sport.duration} 分钟', Colors.blue),
        _buildInfoItem(Icons.fitness_center, sport.difficulty, sport.difficultyColor),
        _buildInfoItem(Icons.sports, sport.equipment, Colors.green),
      ],
    );
  }

  // 窄屏信息行
  Widget _buildInfoRowNarrow(BuildContext context) {
    return Column(
      children: [
        Row(
          mainAxisAlignment: MainAxisAlignment.spaceEvenly,
          children: [
            _buildInfoItem(Icons.local_fire_department, '${sport.calories} 卡路里', Colors.red),
            _buildInfoItem(Icons.timer, '${sport.duration} 分钟', Colors.blue),
          ],
        ),
        const SizedBox(height: 16),
        Row(
          mainAxisAlignment: MainAxisAlignment.spaceEvenly,
          children: [
            _buildInfoItem(Icons.fitness_center, sport.difficulty, sport.difficultyColor),
            _buildInfoItem(Icons.sports, sport.equipment, Colors.green),
          ],
        ),
      ],
    );
  }

  // 信息项组件
  Widget _buildInfoItem(IconData icon, String text, Color color) {
    return Column(
      children: [
        Icon(icon, color: color, size: 24),
        const SizedBox(height: 4),
        Text(
          text,
          style: TextStyle(
            fontSize: 12,
            fontWeight: FontWeight.bold,
            color: color,
          ),
          textAlign: TextAlign.center,
        ),
      ],
    );
  }

  // 宽屏布局
  Widget _buildWideScreenLayout(BuildContext context) {
    return Row(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        // 左侧列
        Expanded(
          child: Column(
            children: [
              _buildBenefitsCard(),
              const SizedBox(height: 16),
              _buildInstructionsCard(),
            ],
          ),
        ),
        const SizedBox(width: 16),
        // 右侧列
        Expanded(
          child: Column(
            children: [
              _buildTipsCard(),
              const SizedBox(height: 16),
              _buildActionButtons(context),
            ],
          ),
        ),
      ],
    );
  }

  // 窄屏布局
  Widget _buildNarrowScreenLayout(BuildContext context) {
    return Column(
      children: [
        _buildBenefitsCard(),
        const SizedBox(height: 16),
        _buildInstructionsCard(),
        const SizedBox(height: 16),
        _buildTipsCard(),
        const SizedBox(height: 24),
        _buildActionButtons(context),
      ],
    );
  }

  // 运动益处卡片
  Widget _buildBenefitsCard() {
    return Card(
      elevation: 4,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: Padding(
        padding: const EdgeInsets.all(16.0),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Icon(Icons.favorite, color: Colors.red, size: 24),
                const SizedBox(width: 8),
                const Text(
                  '运动益处',
                  style: TextStyle(
                    fontSize: 18,
                    fontWeight: FontWeight.bold,
                  ),
                ),
              ],
            ),
            const SizedBox(height: 12),
            ...sport.benefits.map((benefit) => Padding(
              padding: const EdgeInsets.symmetric(vertical: 4.0),
              child: Row(
                children: [
                  Icon(Icons.check_circle, color: Colors.green, size: 16),
                  const SizedBox(width: 8),
                  Expanded(child: Text(benefit)),
                ],
              ),
            )).toList(),
          ],
        ),
      ),
    );
  }

  // 运动指导卡片
  Widget _buildInstructionsCard() {
    return Card(
      elevation: 4,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: Padding(
        padding: const EdgeInsets.all(16.0),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Icon(Icons.list_alt, color: Colors.blue, size: 24),
                const SizedBox(width: 8),
                const Text(
                  '运动指导',
                  style: TextStyle(
                    fontSize: 18,
                    fontWeight: FontWeight.bold,
                  ),
                ),
              ],
            ),
            const SizedBox(height: 12),
            ...sport.instructions.asMap().entries.map((entry) {
              final index = entry.key;
              final instruction = entry.value;
              return Padding(
                padding: const EdgeInsets.symmetric(vertical: 4.0),
                child: Row(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Container(
                      width: 24,
                      height: 24,
                      decoration: BoxDecoration(
                        color: sport.color,
                        borderRadius: BorderRadius.circular(12),
                      ),
                      child: Center(
                        child: Text(
                          '${index + 1}',
                          style: const TextStyle(
                            color: Colors.white,
                            fontSize: 12,
                            fontWeight: FontWeight.bold,
                          ),
                        ),
                      ),
                    ),
                    const SizedBox(width: 8),
                    Expanded(child: Text(instruction)),
                  ],
                ),
              );
            }).toList(),
          ],
        ),
      ),
    );
  }

  // 运动贴士卡片
  Widget _buildTipsCard() {
    return Card(
      elevation: 4,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: Padding(
        padding: const EdgeInsets.all(16.0),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Icon(Icons.lightbulb, color: Colors.orange, size: 24),
                const SizedBox(width: 8),
                const Text(
                  '运动贴士',
                  style: TextStyle(
                    fontSize: 18,
                    fontWeight: FontWeight.bold,
                  ),
                ),
              ],
            ),
            const SizedBox(height: 12),
            ...sport.tips.map((tip) => Padding(
              padding: const EdgeInsets.symmetric(vertical: 4.0),
              child: Row(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Icon(Icons.star, color: Colors.orange, size: 16),
                  const SizedBox(width: 8),
                  Expanded(child: Text(tip)),
                ],
              ),
            )).toList(),
          ],
        ),
      ),
    );
  }

  // 操作按钮
  Widget _buildActionButtons(BuildContext context) {
    return Column(
      children: [
        SizedBox(
          width: double.infinity,
          height: 48,
          child: ElevatedButton.icon(
            onPressed: () async {
              // 添加到历史记录
              await UserDataService.addToHistory({
                'id': sport.id,
                'name': sport.name,
                'description': sport.description,
                'icon': sport.icon,
              });
              
              if (context.mounted) {
                ScaffoldMessenger.of(context).showSnackBar(
                  SnackBar(content: Text('开始${sport.name}训练 - 功能开发中')),
                );
              }
            },
            icon: const Icon(Icons.play_arrow),
            label: Text('开始${sport.name}'),
            style: ElevatedButton.styleFrom(
              backgroundColor: sport.color,
              foregroundColor: Colors.white,
              shape: RoundedRectangleBorder(
                borderRadius: BorderRadius.circular(24),
              ),
            ),
          ),
        ),
        const SizedBox(height: 12),
        Row(
          children: [
            Expanded(
              child: OutlinedButton.icon(
                onPressed: () async {
                  // 添加到收藏
                  await UserDataService.addToFavorites({
                    'id': sport.id,
                    'name': sport.name,
                    'description': sport.description,
                    'icon': sport.icon,
                  });
                  
                  if (context.mounted) {
                    ScaffoldMessenger.of(context).showSnackBar(
                      SnackBar(content: Text('已添加${sport.name}到收藏')),
                    );
                  }
                },
                icon: const Icon(Icons.favorite_border),
                label: const Text('收藏'),
                style: OutlinedButton.styleFrom(
                  foregroundColor: sport.color,
                  side: BorderSide(color: sport.color),
                  shape: RoundedRectangleBorder(
                    borderRadius: BorderRadius.circular(24),
                  ),
                ),
              ),
            ),
            const SizedBox(width: 12),
            Expanded(
              child: OutlinedButton.icon(
                onPressed: () {
                  ScaffoldMessenger.of(context).showSnackBar(
                    const SnackBar(content: Text('分享功能 - 开发中')),
                  );
                },
                icon: const Icon(Icons.share),
                label: const Text('分享'),
                style: OutlinedButton.styleFrom(
                  foregroundColor: sport.color,
                  side: BorderSide(color: sport.color),
                  shape: RoundedRectangleBorder(
                    borderRadius: BorderRadius.circular(24),
                  ),
                ),
              ),
            ),
          ],
        ),
      ],
    );
  }
}