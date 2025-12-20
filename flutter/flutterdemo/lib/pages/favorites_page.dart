import 'package:flutter/material.dart';
import '../services/user_data_service.dart';

class FavoritesPage extends StatefulWidget {
  const FavoritesPage({super.key});

  @override
  State<FavoritesPage> createState() => _FavoritesPageState();
}

class _FavoritesPageState extends State<FavoritesPage> {
  List<Map<String, dynamic>> _favorites = [];
  bool _isLoading = true;

  @override
  void initState() {
    super.initState();
    _loadFavorites();
  }

  Future<void> _loadFavorites() async {
    try {
      final favorites = await UserDataService.getFavorites();
      setState(() {
        _favorites = favorites;
        _isLoading = false;
      });
    } catch (e) {
      setState(() {
        _isLoading = false;
      });
      _showMessage('加载收藏失败: $e');
    }
  }

  Future<void> _removeFromFavorites(String itemId) async {
    final success = await UserDataService.removeFromFavorites(itemId);
    if (success) {
      _loadFavorites(); // 重新加载
      _showMessage('已取消收藏');
    } else {
      _showMessage('取消收藏失败');
    }
  }

  void _showMessage(String message) {
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(content: Text(message)),
    );
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('我的收藏'),
        backgroundColor: Colors.pink[100],
        elevation: 1,
      ),
      body: _isLoading
          ? const Center(child: CircularProgressIndicator())
          : _favorites.isEmpty
              ? _buildEmptyState()
              : _buildFavoritesList(),
    );
  }

  Widget _buildEmptyState() {
    return Center(
      child: Column(
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          Icon(
            Icons.favorite_border,
            size: 80,
            color: Colors.grey[400],
          ),
          const SizedBox(height: 16),
          Text(
            '暂无收藏内容',
            style: TextStyle(
              fontSize: 18,
              color: Colors.grey[600],
            ),
          ),
          const SizedBox(height: 8),
          Text(
            '在运动页面点击收藏按钮添加喜欢的项目',
            style: TextStyle(
              fontSize: 14,
              color: Colors.grey[500],
            ),
          ),
        ],
      ),
    );
  }

  Widget _buildFavoritesList() {
    return ListView.builder(
      padding: const EdgeInsets.all(16),
      itemCount: _favorites.length,
      itemBuilder: (context, index) {
        final item = _favorites[index];
        return Card(
          margin: const EdgeInsets.only(bottom: 12),
          elevation: 2,
          child: ListTile(
            leading: CircleAvatar(
              backgroundColor: Colors.pink[100],
              child: Icon(
                _getIconForSport(item['name'] ?? ''),
                color: Colors.pink[700],
              ),
            ),
            title: Text(
              item['name'] ?? '未知项目',
              style: const TextStyle(fontWeight: FontWeight.bold),
            ),
            subtitle: Text(
              item['description'] ?? '暂无描述',
              maxLines: 2,
              overflow: TextOverflow.ellipsis,
            ),
            trailing: IconButton(
              icon: const Icon(Icons.favorite, color: Colors.red),
              onPressed: () => _removeFromFavorites(item['id'] ?? ''),
            ),
            onTap: () {
              // 可以在这里添加跳转到详情页的逻辑
              _showMessage('点击了 ${item['name']}');
            },
          ),
        );
      },
    );
  }

  IconData _getIconForSport(String sportName) {
    switch (sportName.toLowerCase()) {
      case '跑步':
      case 'running':
        return Icons.directions_run;
      case '游泳':
      case 'swimming':
        return Icons.pool;
      case '骑行':
      case 'cycling':
        return Icons.directions_bike;
      case '健身':
      case 'fitness':
        return Icons.fitness_center;
      case '瑜伽':
      case 'yoga':
        return Icons.self_improvement;
      case '篮球':
      case 'basketball':
        return Icons.sports_basketball;
      case '足球':
      case 'football':
        return Icons.sports_soccer;
      default:
        return Icons.sports;
    }
  }
}