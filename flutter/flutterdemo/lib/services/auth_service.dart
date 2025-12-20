import 'dart:convert';
import 'package:crypto/crypto.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'storage_service.dart';

class AuthService {
  static const String _usersFileName = 'users.json';
  final StorageService _storageService = StorageService();

  /// 用户数据模型
  Map<String, dynamic> _createUserData(String username, String hashedPassword) {
    return {
      'username': username,
      'password': hashedPassword,
      'createdAt': DateTime.now().toIso8601String(),
      'lastLogin': null,
    };
  }

  /// 密码哈希处理
  String _hashPassword(String password) {
    final bytes = utf8.encode(password);
    final digest = sha256.convert(bytes);
    return digest.toString();
  }

  /// 获取所有用户数据
  Future<Map<String, dynamic>> _getUsersData() async {
    try {
      final data = await _storageService.readJsonFile(_usersFileName);
      return data ?? {};
    } catch (e) {
      // 如果文件不存在或读取失败，返回空的用户数据
      return {};
    }
  }

  /// 保存用户数据
  Future<void> _saveUsersData(Map<String, dynamic> usersData) async {
    await _storageService.writeJsonFile(_usersFileName, usersData);
  }

  /// 设置登录状态
  Future<void> _setLoginStatus(bool isLoggedIn, [String? username]) async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.setBool('is_logged_in', isLoggedIn);
    if (username != null) {
      await prefs.setString('current_user', username);
    } else {
      await prefs.remove('current_user');
    }
  }

  /// 用户注册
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

      // 获取现有用户数据
      final usersData = await _getUsersData();

      // 检查用户名是否已存在
      if (usersData.containsKey(username.trim().toLowerCase())) {
        return false; // 用户名已存在
      }

      // 创建新用户
      final hashedPassword = _hashPassword(password);
      final userData = _createUserData(username.trim(), hashedPassword);
      
      // 保存用户数据（使用小写用户名作为键以避免大小写问题）
      usersData[username.trim().toLowerCase()] = userData;
      await _saveUsersData(usersData);

      return true; // 注册成功
    } catch (e) {
      throw Exception('注册失败: $e');
    }
  }

  /// 用户登录
  Future<bool> login(String username, String password) async {
    try {
      // 验证输入
      if (username.trim().isEmpty || password.isEmpty) {
        return false;
      }

      // 获取用户数据
      final usersData = await _getUsersData();
      final userKey = username.trim().toLowerCase();
      
      if (!usersData.containsKey(userKey)) {
        return false; // 用户不存在
      }

      // 验证密码
      final userData = usersData[userKey] as Map<String, dynamic>;
      final storedPassword = userData['password'] as String;
      final hashedInputPassword = _hashPassword(password);

      if (storedPassword != hashedInputPassword) {
        return false; // 密码错误
      }

      // 更新最后登录时间
      userData['lastLogin'] = DateTime.now().toIso8601String();
      usersData[userKey] = userData;
      await _saveUsersData(usersData);

      // 设置登录状态
      await _setLoginStatus(true, username.trim());

      return true; // 登录成功
    } catch (e) {
      throw Exception('登录失败: $e');
    }
  }

  /// 用户登出
  Future<void> logout() async {
    await _setLoginStatus(false);
  }

  /// 获取当前登录用户
  Future<String?> getCurrentUser() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      return prefs.getString('current_user');
    } catch (e) {
      return null;
    }
  }

  /// 检查是否已登录
  Future<bool> isLoggedIn() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      return prefs.getBool('is_logged_in') ?? false;
    } catch (e) {
      return false;
    }
  }

  /// 检查用户是否存在
  Future<bool> userExists(String username) async {
    try {
      final usersData = await _getUsersData();
      return usersData.containsKey(username.trim().toLowerCase());
    } catch (e) {
      return false;
    }
  }

  /// 获取用户信息（不包含密码）
  Future<Map<String, dynamic>?> getUserInfo(String username) async {
    try {
      final usersData = await _getUsersData();
      final userKey = username.trim().toLowerCase();
      
      if (!usersData.containsKey(userKey)) {
        return null;
      }

      final userData = Map<String, dynamic>.from(usersData[userKey] as Map<String, dynamic>);
      userData.remove('password'); // 移除密码信息
      return userData;
    } catch (e) {
      return null;
    }
  }

  /// 修改密码
  Future<bool> changePassword(String username, String oldPassword, String newPassword) async {
    try {
      // 验证输入
      if (username.trim().isEmpty || oldPassword.isEmpty || newPassword.isEmpty) {
        return false;
      }

      if (newPassword.length < 6) {
        throw Exception('新密码至少需要6个字符');
      }

      // 验证旧密码
      final loginSuccess = await login(username, oldPassword);
      if (!loginSuccess) {
        return false; // 旧密码错误
      }

      // 更新密码
      final usersData = await _getUsersData();
      final userKey = username.trim().toLowerCase();
      final userData = usersData[userKey] as Map<String, dynamic>;
      
      userData['password'] = _hashPassword(newPassword);
      usersData[userKey] = userData;
      await _saveUsersData(usersData);

      return true; // 密码修改成功
    } catch (e) {
      throw Exception('密码修改失败: $e');
    }
  }

  /// 删除用户账户
  Future<bool> deleteUser(String username, String password) async {
    try {
      // 验证密码
      final loginSuccess = await login(username, password);
      if (!loginSuccess) {
        return false; // 密码错误
      }

      // 删除用户
      final usersData = await _getUsersData();
      final userKey = username.trim().toLowerCase();
      usersData.remove(userKey);
      await _saveUsersData(usersData);

      // 如果删除的是当前用户，则登出
      final currentUser = await getCurrentUser();
      if (currentUser?.toLowerCase() == userKey) {
        await logout();
      }

      return true; // 删除成功
    } catch (e) {
      throw Exception('删除用户失败: $e');
    }
  }

  /// 获取所有用户列表（仅用于管理目的，不包含密码）
  Future<List<Map<String, dynamic>>> getAllUsers() async {
    try {
      final usersData = await _getUsersData();
      final usersList = <Map<String, dynamic>>[];

      for (final userData in usersData.values) {
        final userInfo = Map<String, dynamic>.from(userData as Map<String, dynamic>);
        userInfo.remove('password'); // 移除密码信息
        usersList.add(userInfo);
      }

      return usersList;
    } catch (e) {
      return [];
    }
  }
}