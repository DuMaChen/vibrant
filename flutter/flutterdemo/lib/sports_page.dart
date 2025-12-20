import 'package:flutter/material.dart';
import 'models/sport_model.dart';
import 'services/sports_data_service.dart';
import 'pages/sport_detail_page.dart';

class SportsPage extends StatefulWidget {
  const SportsPage({super.key});

  @override
  State<SportsPage> createState() => _SportsPageState();
}

class _SportsPageState extends State<SportsPage> {
  List<SportModel> recommendedSports = [];
  List<SportModel> allSports = [];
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
      
      if (!mounted) return;
      setState(() {
        recommendedSports = sportsData;
        allSports = sportsData;
        isLoading = false;
      });
    } catch (e) {
      if (!mounted) return;
      setState(() {
        errorMessage = '加载运动数据失败: $e';
        isLoading = false;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    return SingleChildScrollView(
      child: Padding(
        padding: const EdgeInsets.all(16.0),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            // 1. 推荐运动板块
            _buildRecommendedSportsSection(),
            const SizedBox(height: 24),
            
            // 2. 运动市场板块
            _buildSportsMarketSection(),
            const SizedBox(height: 24),
            
            // 3. 运动套餐板块
            _buildSportsPackagesSection(),
            const SizedBox(height: 24),
            
            // 4. 自定义运动功能
            _buildCustomSportsSection(),
          ],
        ),
      ),
    );
  }

  // 推荐运动板块
  Widget _buildRecommendedSportsSection() {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        _buildSectionHeader('推荐运动', () {
          // 导航到完整推荐运动列表页面
          _showFullRecommendedSports();
        }),
        const SizedBox(height: 12),
        if (isLoading)
          const Center(child: CircularProgressIndicator())
        else if (errorMessage != null)
          _buildErrorWidget()
        else
          _buildRecommendedSportsPreview(),
      ],
    );
  }

  // 运动市场板块
  Widget _buildSportsMarketSection() {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        _buildSectionTitle('运动市场'),
        const SizedBox(height: 12),
        if (isLoading)
          const Center(child: CircularProgressIndicator())
        else if (errorMessage != null)
          _buildErrorWidget()
        else
          _buildSportsMarketGrid(),
      ],
    );
  }

  // 运动套餐板块
  Widget _buildSportsPackagesSection() {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        _buildSectionHeader('运动套餐', () {
          // 导航到完整套餐列表页面
          _showFullSportsPackages();
        }),
        const SizedBox(height: 12),
        _buildSportsPackagesPreview(),
      ],
    );
  }

  // 自定义运动功能
  Widget _buildCustomSportsSection() {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        _buildSectionTitle('自定义运动'),
        const SizedBox(height: 12),
        _buildUploadSportsButton(),
      ],
    );
  }

  // 构建带导航图标的标题
  Widget _buildSectionHeader(String title, VoidCallback onTap) {
    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: [
        Text(
          title,
          style: const TextStyle(
            fontSize: 20,
            fontWeight: FontWeight.bold,
            color: Colors.black87,
          ),
        ),
        GestureDetector(
          onTap: onTap,
          child: Container(
            padding: const EdgeInsets.all(8),
            decoration: BoxDecoration(
              color: Colors.grey.shade100,
              borderRadius: BorderRadius.circular(20),
            ),
            child: const Icon(
              Icons.chevron_right,
              color: Colors.grey,
              size: 20,
            ),
          ),
        ),
      ],
    );
  }

  // 构建普通标题
  Widget _buildSectionTitle(String title) {
    return Text(
      title,
      style: const TextStyle(
        fontSize: 20,
        fontWeight: FontWeight.bold,
        color: Colors.black87,
      ),
    );
  }

  // 推荐运动预览
  Widget _buildRecommendedSportsPreview() {
    final previewSports = recommendedSports.take(2).toList();
    
    return Column(
      children: previewSports.map((sport) => _buildSportPreviewCard(sport)).toList(),
    );
  }

  // 运动市场网格（与首页保持一致风格）
  Widget _buildSportsMarketGrid() {
    return GridView.builder(
      shrinkWrap: true,
      physics: const NeverScrollableScrollPhysics(),
      gridDelegate: const SliverGridDelegateWithFixedCrossAxisCount(
        crossAxisCount: 2,
        childAspectRatio: 1.2,
        crossAxisSpacing: 12,
        mainAxisSpacing: 12,
      ),
      itemCount: allSports.length,
      itemBuilder: (context, index) {
        final sport = allSports[index];
        return _buildSportMarketCard(sport);
      },
    );
  }

  // 运动套餐预览
  Widget _buildSportsPackagesPreview() {
    return Column(
      children: [
        _buildPackagePreviewCard(
          '初学者套餐',
          '跑步 + 瑜伽 + 游泳',
          '适合运动新手的基础套餐',
          Colors.green,
          Icons.school,
        ),
        const SizedBox(height: 12),
        _buildPackagePreviewCard(
          '进阶训练套餐',
          '健身 + 骑行 + 登山',
          '提升体能的进阶训练组合',
          Colors.orange,
          Icons.trending_up,
        ),
      ],
    );
  }

  // 上传运动按钮
  Widget _buildUploadSportsButton() {
    return Container(
      width: double.infinity,
      height: 120,
      decoration: BoxDecoration(
        color: Colors.blue.shade50,
        borderRadius: BorderRadius.circular(16),
        border: Border.all(
          color: Colors.blue.shade200,
          width: 2,
          style: BorderStyle.solid,
        ),
      ),
      child: Material(
        color: Colors.transparent,
        child: InkWell(
          borderRadius: BorderRadius.circular(16),
          onTap: _uploadCustomSport,
          child: Column(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              Icon(
                Icons.cloud_upload_outlined,
                size: 40,
                color: Colors.blue.shade600,
              ),
              const SizedBox(height: 8),
              Text(
                '上传运动',
                style: TextStyle(
                  fontSize: 18,
                  fontWeight: FontWeight.bold,
                  color: Colors.blue.shade700,
                ),
              ),
              const SizedBox(height: 4),
              Text(
                '创建您的专属运动项目',
                style: TextStyle(
                  fontSize: 14,
                  color: Colors.blue.shade600,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }

  // 运动预览卡片
  Widget _buildSportPreviewCard(SportModel sport) {
    return Container(
      margin: const EdgeInsets.only(bottom: 12),
      child: Card(
        elevation: 3,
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
              const SizedBox(height: 4),
              Text(
                sport.description,
                style: TextStyle(color: Colors.grey.shade600, fontSize: 14),
              ),
              const SizedBox(height: 8),
              Row(
                children: [
                  _buildInfoChip('${sport.calories} 卡路里', Icons.local_fire_department),
                  const SizedBox(width: 8),
                  _buildInfoChip('${sport.duration} 分钟', Icons.access_time),
                ],
              ),
            ],
          ),
          onTap: () => _navigateToSportDetail(sport),
        ),
      ),
    );
  }

  // 运动市场卡片（与首页风格一致）
  Widget _buildSportMarketCard(SportModel sport) {
    return Card(
      elevation: 3,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: InkWell(
        borderRadius: BorderRadius.circular(16),
        onTap: () => _navigateToSportDetail(sport),
        child: Padding(
          padding: const EdgeInsets.all(16),
          child: Column(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              CircleAvatar(
                backgroundColor: sport.color.withOpacity(0.2),
                radius: 24,
                child: Icon(sport.iconData, color: sport.color, size: 24),
              ),
              const SizedBox(height: 12),
              Text(
                sport.name,
                style: const TextStyle(
                  fontWeight: FontWeight.bold,
                  fontSize: 16,
                ),
                textAlign: TextAlign.center,
              ),
              const SizedBox(height: 4),
              Text(
                '${sport.calories} 卡路里',
                style: TextStyle(
                  color: Colors.grey.shade600,
                  fontSize: 12,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }

  // 套餐预览卡片
  Widget _buildPackagePreviewCard(
    String title,
    String sports,
    String description,
    Color color,
    IconData icon,
  ) {
    return Card(
      elevation: 3,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: ListTile(
        contentPadding: const EdgeInsets.all(16),
        leading: CircleAvatar(
          backgroundColor: color.withOpacity(0.2),
          radius: 28,
          child: Icon(icon, color: color, size: 28),
        ),
        title: Text(
          title,
          style: const TextStyle(fontWeight: FontWeight.bold, fontSize: 18),
        ),
        subtitle: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const SizedBox(height: 4),
            Text(
              sports,
              style: TextStyle(
                color: color,
                fontSize: 14,
                fontWeight: FontWeight.w500,
              ),
            ),
            const SizedBox(height: 4),
            Text(
              description,
              style: TextStyle(color: Colors.grey.shade600, fontSize: 14),
            ),
          ],
        ),
        onTap: () {
          // 处理套餐点击事件
          _showPackageDetail(title);
        },
      ),
    );
  }

  // 信息标签
  Widget _buildInfoChip(String text, IconData icon) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      decoration: BoxDecoration(
        color: Colors.grey.shade100,
        borderRadius: BorderRadius.circular(12),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          Icon(icon, size: 14, color: Colors.grey.shade600),
          const SizedBox(width: 4),
          Text(
            text,
            style: TextStyle(
              fontSize: 12,
              color: Colors.grey.shade600,
            ),
          ),
        ],
      ),
    );
  }

  // 错误提示组件
  Widget _buildErrorWidget() {
    return Container(
      padding: const EdgeInsets.all(16),
      child: Column(
        children: [
          Icon(Icons.error_outline, size: 48, color: Colors.red.shade300),
          const SizedBox(height: 8),
          Text(
            errorMessage ?? '加载失败',
            style: TextStyle(color: Colors.red.shade600),
            textAlign: TextAlign.center,
          ),
          const SizedBox(height: 8),
          ElevatedButton(
            onPressed: _loadSportsData,
            child: const Text('重试'),
          ),
        ],
      ),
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

  // 显示完整推荐运动列表
  void _showFullRecommendedSports() {
    showModalBottomSheet(
      context: context,
      isScrollControlled: true,
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.vertical(top: Radius.circular(20)),
      ),
      builder: (context) => DraggableScrollableSheet(
        initialChildSize: 0.8,
        maxChildSize: 0.95,
        minChildSize: 0.5,
        builder: (context, scrollController) => Container(
          padding: const EdgeInsets.all(16),
          child: Column(
            children: [
              Container(
                width: 40,
                height: 4,
                decoration: BoxDecoration(
                  color: Colors.grey.shade300,
                  borderRadius: BorderRadius.circular(2),
                ),
              ),
              const SizedBox(height: 16),
              const Text(
                '推荐运动',
                style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold),
              ),
              const SizedBox(height: 16),
              Expanded(
                child: ListView.builder(
                  controller: scrollController,
                  itemCount: recommendedSports.length,
                  itemBuilder: (context, index) {
                    return _buildSportPreviewCard(recommendedSports[index]);
                  },
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }

  // 显示完整套餐列表
  void _showFullSportsPackages() {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('运动套餐'),
        content: const Text('完整的运动套餐功能正在开发中，敬请期待！'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text('确定'),
          ),
        ],
      ),
    );
  }

  // 上传自定义运动
  void _uploadCustomSport() {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('上传运动'),
        content: const Text('自定义运动上传功能正在开发中，敬请期待！'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text('确定'),
          ),
        ],
      ),
    );
  }

  // 显示套餐详情
  void _showPackageDetail(String packageName) {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: Text(packageName),
        content: Text('$packageName 的详细信息正在开发中，敬请期待！'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text('确定'),
          ),
        ],
      ),
    );
  }
}
