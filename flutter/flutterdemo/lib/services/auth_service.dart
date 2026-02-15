import 'package:shared_preferences/shared_preferences.dart';
import 'api_service.dart';

class AuthService {
  // 设置登录状态
  Future<void> _setLoginStatus(bool isLoggedIn, [String? username, String? token]) async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.setBool('is_logged_in', isLoggedIn);
    if (isLoggedIn && username != null && token != null) {
      await prefs.setString('current_user', username);
      await ApiService.saveToken(token);
    } else {
      await prefs.remove('current_user');
      await ApiService.clearToken();
    }
  }

  // 用户注册
  Future<bool> register(String username, String password) async {
    try {
      // 验证输入
      if (username.trim().isEmpty || password.isEmpty) {
        throw Exception('用户名和密码不能为空');
      }

      if (username.trim().length < 3) {
        throw Exception('用户名至少需要3个字符');
      }

      if (password.length < 6) {
        throw Exception('密码至少需要6个字符');
      }

      // 调用后端 API 注册
      final response = await ApiService.post('/auth/register', body: {
        'username': username.trim(),
        'password': password,
      });

      // 注册成功后自动保存 Token 并登录
      if (response != null && response['token'] != null) {
        await _setLoginStatus(true, response['user']['username'], response['token']);
        return true;
      }
      
      return false;
    } catch (e) {
      throw Exception('注册失败: $e');
    }
  }

  // 用户登录
  Future<bool> login(String username, String password) async {
    try {
      // 验证输入
      if (username.trim().isEmpty || password.isEmpty) {
        return false;
      }

      // 调用后端 API 登录
      final response = await ApiService.post('/auth/login', body: {
        'username': username.trim(),
        'password': password,
      });

      if (response != null && response['token'] != null) {
        await _setLoginStatus(true, response['user']['username'], response['token']);
        return true;
      }

      return false;
    } catch (e) {
      throw Exception('登录失败: $e');
    }
  }

  // 用户登出
  Future<void> logout() async {
    await _setLoginStatus(false);
  }

  // 获取当前登录用户
  Future<String?> getCurrentUser() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      return prefs.getString('current_user');
    } catch (e) {
      return null;
    }
  }

  // 检查是否已登录
  Future<bool> isLoggedIn() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      final loggedIn = prefs.getBool('is_logged_in') ?? false;
      final token = await ApiService.getToken();
      return loggedIn && token != null;
    } catch (e) {
      return false;
    }
  }

  // 检查用户是否存在 (后端接口未提供单独检查，暂不可用)
  // 可以通过尝试注册来判断，但这里为了兼容旧代码接口暂时保留并返回 false
  Future<bool> userExists(String username) async {
    // 实际应由后端处理，前端不应直接检查
    return false; 
  }

  // 获取用户信息（不包含密码）
  // 实际上应该调用 /user/profile，这里为了兼容旧代码接口暂时保留
  Future<Map<String, dynamic>?> getUserInfo(String username) async {
    try {
      final response = await ApiService.get('/user/profile');
      return response;
    } catch (e) {
      return null;
    }
  }

  // 修改密码 (后端接口未提供，暂不可用)
  Future<bool> changePassword(String username, String oldPassword, String newPassword) async {
    // 需后端添加修改密码接口
    throw UnimplementedError('后端暂不支持修改密码');
  }

  // 删除用户账户 (后端接口未提供，暂不可用)
  Future<bool> deleteUser(String username, String password) async {
    // 需后端添加删除用户接口
    throw UnimplementedError('后端暂不支持删除用户');
  }

  // 获取所有用户列表（仅用于管理目的，不包含密码）
  // 普通用户无权限获取所有用户
  Future<List<Map<String, dynamic>>> getAllUsers() async {
    return [];
  }
}
