import 'dart:convert';
import 'package:flutter/services.dart';
import '../models/sport_model.dart';

class SportsDataService {
  static SportsDataService? _instance;
  static SportsDataService get instance => _instance ??= SportsDataService._();
  
  SportsDataService._();

  SportsData? _cachedData;

  // 加载运动数据
  Future<SportsData> loadSportsData() async {
    if (_cachedData != null) {
      return _cachedData!;
    }

    try {
      // 从assets加载JSON文件
      final String jsonString = await rootBundle.loadString('assets/data/sports_data.json');
      
      if (jsonString.isEmpty) {
        print('JSON文件为空，使用默认数据');
        return _getDefaultSportsData();
      }
      
      final Map<String, dynamic> jsonData = json.decode(jsonString);
      
      if (jsonData.isEmpty) {
        print('JSON数据为空，使用默认数据');
        return _getDefaultSportsData();
      }
      
      _cachedData = SportsData.fromJson(jsonData);
      
      // 验证数据完整性
      if (_cachedData!.recommendedSports.isEmpty) {
        print('推荐运动列表为空，使用默认数据');
        return _getDefaultSportsData();
      }
      
      return _cachedData!;
    } catch (e) {
      print('加载运动数据失败: $e');
      // 返回默认数据
      return _getDefaultSportsData();
    }
  }

  // 获取推荐运动列表
  Future<List<SportModel>> getRecommendedSports() async {
    final sportsData = await loadSportsData();
    return sportsData.recommendedSports;
  }

  // 根据ID获取运动详情
  Future<SportModel?> getSportById(String id) async {
    final sportsData = await loadSportsData();
    try {
      return sportsData.recommendedSports.firstWhere((sport) => sport.id == id);
    } catch (e) {
      return null;
    }
  }

  // 根据分类获取运动列表
  Future<List<SportModel>> getSportsByCategory(String categoryId) async {
    final sportsData = await loadSportsData();
    final category = sportsData.sportCategories
        .where((cat) => cat.id == categoryId)
        .firstOrNull;
    
    if (category == null) return [];
    
    return sportsData.recommendedSports
        .where((sport) => category.sports.contains(sport.id))
        .toList();
  }

  // 获取运动分类列表
  Future<List<SportCategory>> getSportCategories() async {
    final sportsData = await loadSportsData();
    return sportsData.sportCategories;
  }

  // 搜索运动
  Future<List<SportModel>> searchSports(String query) async {
    final sportsData = await loadSportsData();
    final lowerQuery = query.toLowerCase();
    
    return sportsData.recommendedSports.where((sport) {
      return sport.name.toLowerCase().contains(lowerQuery) ||
             sport.description.toLowerCase().contains(lowerQuery) ||
             sport.benefits.any((benefit) => benefit.toLowerCase().contains(lowerQuery));
    }).toList();
  }

  // 清除缓存
  void clearCache() {
    _cachedData = null;
  }

  // 默认数据（当JSON加载失败时使用）
  SportsData _getDefaultSportsData() {
    return SportsData(
      recommendedSports: [
        SportModel(
          id: 'running',
          name: '跑步',
          description: '有氧运动，增强心肺功能',
          icon: 'directions_run',
          colorValue: 0xFF2196F3,
          calories: 300,
          duration: 30,
          difficulty: '初级',
          equipment: '跑鞋',
          benefits: ['增强心肺功能', '燃烧脂肪'],
          instructions: ['选择合适的跑鞋', '进行热身运动'],
          tips: ['从慢跑开始', '保持正确姿势'],
        ),
        SportModel(
          id: 'swimming',
          name: '游泳',
          description: '全身运动，低冲击',
          icon: 'pool',
          colorValue: 0xFF4CAF50,
          calories: 400,
          duration: 45,
          difficulty: '中级',
          equipment: '泳衣、泳镜',
          benefits: ['全身肌肉锻炼', '低关节冲击'],
          instructions: ['准备游泳装备', '进行热身'],
          tips: ['从浅水区开始', '注意安全'],
        ),
        SportModel(
          id: 'cycling',
          name: '骑行',
          description: '户外运动，锻炼腿部',
          icon: 'directions_bike',
          colorValue: 0xFFFF9800,
          calories: 500,
          duration: 60,
          difficulty: '初级',
          equipment: '自行车、头盔',
          benefits: ['锻炼腿部肌肉', '环保出行'],
          instructions: ['检查自行车', '佩戴安全装备'],
          tips: ['选择平坦路段', '注意交通安全'],
        ),
        SportModel(
          id: 'fitness',
          name: '健身',
          description: '力量训练，塑造肌肉',
          icon: 'fitness_center',
          colorValue: 0xFF9C27B0,
          calories: 350,
          duration: 50,
          difficulty: '中级',
          equipment: '哑铃、杠铃',
          benefits: ['增强肌肉力量', '塑造身材'],
          instructions: ['制定训练计划', '充分热身'],
          tips: ['寻求专业指导', '循序渐进'],
        ),
      ],
      sportCategories: [
        SportCategory(
          id: 'cardio',
          name: '有氧运动',
          sports: ['running', 'swimming', 'cycling'],
        ),
        SportCategory(
          id: 'strength',
          name: '力量训练',
          sports: ['fitness'],
        ),
      ],
    );
  }
}