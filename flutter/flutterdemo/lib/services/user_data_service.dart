import 'dart:convert';
import 'package:flutter/services.dart';
import 'package:shared_preferences/shared_preferences.dart';

class UserDataService {
  static const String _userDataKey = 'user_data';
  
  // 用户数据模型
  static Map<String, dynamic> _defaultUserData = {
    'userName': '张三',
    'avatar': '',
    'favorites': <Map<String, dynamic>>[],
    'history': <Map<String, dynamic>>[],
  };

  // 获取用户数据
  static Future<Map<String, dynamic>> getUserData() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      final userData = prefs.getString(_userDataKey);
      
      if (userData != null) {
        return json.decode(userData);
      } else {
        // 首次使用，从assets加载默认数据
        return _defaultUserData;
      }
    } catch (e) {
      print('获取用户数据失败: $e');
      return _defaultUserData;
    }
  }

  // 保存用户数据
  static Future<bool> saveUserData(Map<String, dynamic> userData) async {
    try {
      final prefs = await SharedPreferences.getInstance();
      await prefs.setString(_userDataKey, json.encode(userData));
      return true;
    } catch (e) {
      print('保存用户数据失败: $e');
      return false;
    }
  }

  // 更新用户名
  static Future<bool> updateUserName(String newName) async {
    try {
      final userData = await getUserData();
      userData['userName'] = newName;
      return await saveUserData(userData);
    } catch (e) {
      print('更新用户名失败: $e');
      return false;
    }
  }

  // 更新头像路径
  static Future<bool> updateAvatar(String avatarPath) async {
    try {
      final userData = await getUserData();
      userData['avatar'] = avatarPath;
      return await saveUserData(userData);
    } catch (e) {
      print('更新头像失败: $e');
      return false;
    }
  }

  // 添加到收藏
  static Future<bool> addToFavorites(Map<String, dynamic> item) async {
    try {
      final userData = await getUserData();
      List<dynamic> favorites = userData['favorites'] ?? [];
      
      // 检查是否已收藏
      bool alreadyExists = favorites.any((fav) => fav['id'] == item['id']);
      if (alreadyExists) {
        return false; // 已存在
      }
      
      favorites.insert(0, item);
      
      // 限制收藏数量为10
      if (favorites.length > 10) {
        favorites = favorites.take(10).toList();
      }
      
      userData['favorites'] = favorites;
      return await saveUserData(userData);
    } catch (e) {
      print('添加收藏失败: $e');
      return false;
    }
  }

  // 从收藏中移除
  static Future<bool> removeFromFavorites(String itemId) async {
    try {
      final userData = await getUserData();
      List<dynamic> favorites = userData['favorites'] ?? [];
      
      favorites.removeWhere((fav) => fav['id'] == itemId);
      userData['favorites'] = favorites;
      
      return await saveUserData(userData);
    } catch (e) {
      print('移除收藏失败: $e');
      return false;
    }
  }

  // 添加到历史记录
  static Future<bool> addToHistory(Map<String, dynamic> item) async {
    try {
      final userData = await getUserData();
      List<dynamic> history = userData['history'] ?? [];
      
      // 移除已存在的相同项目
      history.removeWhere((hist) => hist['id'] == item['id']);
      
      // 添加到开头
      history.insert(0, {
        ...item,
        'visitTime': DateTime.now().toIso8601String(),
      });
      
      // 限制历史记录数量为10
      if (history.length > 10) {
        history = history.take(10).toList();
      }
      
      userData['history'] = history;
      return await saveUserData(userData);
    } catch (e) {
      print('添加历史记录失败: $e');
      return false;
    }
  }

  // 清空历史记录
  static Future<bool> clearHistory() async {
    try {
      final userData = await getUserData();
      userData['history'] = <Map<String, dynamic>>[];
      return await saveUserData(userData);
    } catch (e) {
      print('清空历史记录失败: $e');
      return false;
    }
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
      final userData = await getUserData();
      return List<Map<String, dynamic>>.from(userData['history'] ?? []);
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