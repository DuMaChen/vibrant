import 'dart:convert';
import 'package:flutter/services.dart';
import '../models/sport_model.dart';
import 'api_service.dart';

class SportsDataService {
  static SportsDataService? _instance;
  static SportsDataService get instance => _instance ??= SportsDataService._();
  
  SportsDataService._();

  // 加载运动数据 (保留以兼容旧代码，但实际会优先尝试从API获取)
  Future<SportsData> loadSportsData() async {
    try {
      final sports = await getRecommendedSports();
      final categories = await getSportCategories();
      
      return SportsData(
        recommendedSports: sports,
        sportCategories: categories,
      );
    } catch (e) {
      print('从API加载运动数据失败，尝试本地回退: $e');
      return _loadLocalSportsData();
    }
  }

  // 从本地JSON加载 (回退方案)
  Future<SportsData> _loadLocalSportsData() async {
    try {
      final String jsonString = await rootBundle.loadString('assets/data/sports_data.json');
      final Map<String, dynamic> jsonData = json.decode(jsonString);
      return SportsData.fromJson(jsonData);
    } catch (e) {
      print('加载本地数据失败: $e');
      return SportsData(recommendedSports: [], sportCategories: []);
    }
  }

  // 获取推荐运动列表
  Future<List<SportModel>> getRecommendedSports() async {
    try {
      final List<dynamic>? response = await ApiService.get('/sports');
      if (response != null) {
        return response.map((item) => SportModel.fromJson(item)).toList();
      }
      return [];
    } catch (e) {
      print('获取推荐运动失败: $e');
      // 回退到本地
      final localData = await _loadLocalSportsData();
      return localData.recommendedSports;
    }
  }

  // 根据ID获取运动详情
  Future<SportModel?> getSportById(String id) async {
    try {
      final response = await ApiService.get('/sports/$id');
      if (response != null) {
        return SportModel.fromJson(response);
      }
      return null;
    } catch (e) {
      print('获取运动详情失败: $e');
      // 回退到本地
      final localData = await _loadLocalSportsData();
      try {
        return localData.recommendedSports.firstWhere((sport) => sport.id == id);
      } catch (_) {
        return null;
      }
    }
  }

  // 根据分类获取运动列表
  Future<List<SportModel>> getSportsByCategory(String categoryId) async {
    try {
      final List<dynamic>? response = await ApiService.get('/sports?category=$categoryId');
      if (response != null) {
        return response.map((item) => SportModel.fromJson(item)).toList();
      }
      return [];
    } catch (e) {
      print('按分类获取运动失败: $e');
      // 回退到本地
      final localData = await _loadLocalSportsData();
      final category = localData.sportCategories
          .where((cat) => cat.id == categoryId)
          .firstOrNull;
      
      if (category == null) return [];
      
      return localData.recommendedSports
          .where((sport) => category.sports.contains(sport.id))
          .toList();
    }
  }

  // 获取运动分类列表
  Future<List<SportCategory>> getSportCategories() async {
    try {
      final List<dynamic>? response = await ApiService.get('/sports/categories/all');
      if (response != null) {
        return response.map((item) => SportCategory.fromJson(item)).toList();
      }
      return [];
    } catch (e) {
      print('获取分类列表失败: $e');
      // 回退到本地
      final localData = await _loadLocalSportsData();
      return localData.sportCategories;
    }
  }

  // 搜索运动
  Future<List<SportModel>> searchSports(String query) async {
    // 后端暂无搜索接口，先获取所有再过滤
    try {
      final allSports = await getRecommendedSports();
      final lowerQuery = query.toLowerCase();
      
      return allSports.where((sport) {
        return sport.name.toLowerCase().contains(lowerQuery) ||
               sport.description.toLowerCase().contains(lowerQuery) ||
               sport.benefits.any((benefit) => benefit.toLowerCase().contains(lowerQuery));
      }).toList();
    } catch (e) {
      return [];
    }
  }

  // 清除缓存 (不再需要)
  void clearCache() {
  }
}
