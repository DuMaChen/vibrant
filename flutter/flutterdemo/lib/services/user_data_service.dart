import 'api_service.dart';

class UserDataService {
  // 获取用户完整数据 (Profile + Favorites + History)
  // 为了兼容前端原有逻辑，这里聚合多个接口的数据
  static Future<Map<String, dynamic>> getUserData() async {
    try {
      // 1. 获取 Profile (包含 Favorites 和 Recent History)
      final profile = await ApiService.get('/user/profile');
      if (profile == null) {
        return _getDefaultUserData();
      }

      // 2. 获取完整 History (如果 profile 中的 recent_history 不够用)
      // 这里为了简单，先使用 profile 中的 recent_history，或者单独调用 getHistory
      final history = await ApiService.get('/user/history');

      return {
        'userName': profile['username'],
        'avatar': profile['avatar'] ?? '',
        'favorites': profile['favorites'] ?? [],
        'history': history ?? [],
      };
    } catch (e) {
      print('获取用户数据失败: $e');
      return _getDefaultUserData();
    }
  }

  static Map<String, dynamic> _getDefaultUserData() {
    return {
      'userName': '未登录',
      'avatar': '',
      'favorites': [],
      'history': [],
    };
  }

  // 保存用户数据 (不再需要，由后端管理)
  static Future<bool> saveUserData(Map<String, dynamic> userData) async {
    return true; 
  }

  // 更新用户名 (后端暂不支持修改用户名)
  static Future<bool> updateUserName(String newName) async {
    // 后端目前没有提供修改用户名的接口
    print('后端暂不支持修改用户名');
    return false;
  }

  // 更新头像
  static Future<bool> updateAvatar(String avatarPath) async {
    try {
      await ApiService.put('/user/profile', body: {
        'avatar': avatarPath,
      });
      return true;
    } catch (e) {
      print('更新头像失败: $e');
      return false;
    }
  }

  // 添加到收藏
  static Future<bool> addToFavorites(Map<String, dynamic> item) async {
    try {
      await ApiService.post('/user/favorites', body: {
        'sportId': item['id'],
      });
      return true;
    } catch (e) {
      print('添加收藏失败: $e');
      return false;
    }
  }

  // 从收藏中移除
  static Future<bool> removeFromFavorites(String itemId) async {
    try {
      await ApiService.delete('/user/favorites/$itemId');
      return true;
    } catch (e) {
      print('移除收藏失败: $e');
      return false;
    }
  }

  // 添加到历史记录
  static Future<bool> addToHistory(Map<String, dynamic> item) async {
    try {
      // 构造符合后端要求的 body
      // 后端需要: sportId, duration (必填)
      // 前端 item 包含: id (即 sportId), duration (可能存在), calories (可能存在)
      await ApiService.post('/user/history', body: {
        'sportId': item['id'],
        'duration': item['duration'] ?? 30, // 默认 30 分钟
        'caloriesBurned': item['calories'] ?? 0,
        'notes': '自动记录',
        'date': DateTime.now().toIso8601String(),
      });
      return true;
    } catch (e) {
      print('添加历史记录失败: $e');
      return false;
    }
  }

  // 清空历史记录 (后端暂未提供清空接口)
  static Future<bool> clearHistory() async {
    print('后端暂不支持清空历史记录');
    return false;
  }

  // 获取收藏列表
  static Future<List<Map<String, dynamic>>> getFavorites() async {
    try {
      final userData = await getUserData();
      return List<Map<String, dynamic>>.from(userData['favorites'] ?? []);
    } catch (e) {
      print('获取收藏列表失败: $e');
      return [];
    }
  }

  // 获取历史记录
  static Future<List<Map<String, dynamic>>> getHistory() async {
    try {
      final history = await ApiService.get('/user/history');
      return List<Map<String, dynamic>>.from(history ?? []);
    } catch (e) {
      print('获取历史记录失败: $e');
      return [];
    }
  }

  // 检查是否已收藏
  static Future<bool> isFavorite(String itemId) async {
    try {
      final favorites = await getFavorites();
      return favorites.any((fav) => fav['id'] == itemId);
    } catch (e) {
      print('检查收藏状态失败: $e');
      return false;
    }
  }
}
