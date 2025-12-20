import 'package:flutter/material.dart';

class SportModel {
  final String id;
  final String name;
  final String description;
  final String icon;
  final int colorValue;
  final int calories;
  final int duration;
  final String difficulty;
  final String equipment;
  final List<String> benefits;
  final List<String> instructions;
  final List<String> tips;

  const SportModel({
    required this.id,
    required this.name,
    required this.description,
    required this.icon,
    required this.colorValue,
    required this.calories,
    required this.duration,
    required this.difficulty,
    required this.equipment,
    required this.benefits,
    required this.instructions,
    required this.tips,
  });

  // 从JSON创建SportModel实例
  factory SportModel.fromJson(Map<String, dynamic> json) {
    return SportModel(
      id: json['id']?.toString() ?? '',
      name: json['name']?.toString() ?? '',
      description: json['description']?.toString() ?? '',
      icon: json['icon']?.toString() ?? 'sports',
      colorValue: _parseColorValue(json['color']),
      calories: _parseInt(json['calories']),
      duration: _parseInt(json['duration']),
      difficulty: json['difficulty']?.toString() ?? '初级',
      equipment: json['equipment']?.toString() ?? '',
      benefits: _parseStringList(json['benefits']),
      instructions: _parseStringList(json['instructions']),
      tips: _parseStringList(json['tips']),
    );
  }

  // 安全解析颜色值
  static int _parseColorValue(dynamic value) {
    if (value == null) return 0xFF2196F3;
    
    if (value is int) return value;
    
    String colorStr = value.toString();
    if (colorStr.startsWith('0x') || colorStr.startsWith('0X')) {
      return int.tryParse(colorStr) ?? 0xFF2196F3;
    }
    
    return int.tryParse(colorStr) ?? 0xFF2196F3;
  }

  // 安全解析整数
  static int _parseInt(dynamic value) {
    if (value == null) return 0;
    if (value is int) return value;
    return int.tryParse(value.toString()) ?? 0;
  }

  // 安全解析字符串列表
  static List<String> _parseStringList(dynamic value) {
    if (value == null) return [];
    if (value is List) {
      return value.map((item) => item?.toString() ?? '').where((str) => str.isNotEmpty).toList();
    }
    return [];
  }

  // 转换为JSON
  Map<String, dynamic> toJson() {
    return {
      'id': id,
      'name': name,
      'description': description,
      'icon': icon,
      'color': '0x${colorValue.toRadixString(16).toUpperCase()}',
      'calories': calories,
      'duration': duration,
      'difficulty': difficulty,
      'equipment': equipment,
      'benefits': benefits,
      'instructions': instructions,
      'tips': tips,
    };
  }

  // 获取颜色对象
  Color get color => Color(colorValue);

  // 获取图标数据
  IconData get iconData {
    switch (icon) {
      case 'directions_run':
        return Icons.directions_run;
      case 'pool':
        return Icons.pool;
      case 'directions_bike':
        return Icons.directions_bike;
      case 'fitness_center':
        return Icons.fitness_center;
      case 'self_improvement':
        return Icons.self_improvement;
      case 'hiking':
        return Icons.hiking;
      default:
        return Icons.sports;
    }
  }

  // 获取难度颜色
  Color get difficultyColor {
    switch (difficulty) {
      case '初级':
        return Colors.green;
      case '中级':
        return Colors.orange;
      case '高级':
        return Colors.red;
      default:
        return Colors.grey;
    }
  }
}

class SportCategory {
  final String id;
  final String name;
  final List<String> sports;

  const SportCategory({
    required this.id,
    required this.name,
    required this.sports,
  });

  factory SportCategory.fromJson(Map<String, dynamic> json) {
    return SportCategory(
      id: json['id']?.toString() ?? '',
      name: json['name']?.toString() ?? '',
      sports: _parseStringList(json['sports']),
    );
  }

  // 安全解析字符串列表
  static List<String> _parseStringList(dynamic value) {
    if (value == null) return [];
    if (value is List) {
      return value.map((item) => item?.toString() ?? '').where((str) => str.isNotEmpty).toList();
    }
    return [];
  }

  Map<String, dynamic> toJson() {
    return {
      'id': id,
      'name': name,
      'sports': sports,
    };
  }
}

class SportsData {
  final List<SportModel> recommendedSports;
  final List<SportCategory> sportCategories;

  const SportsData({
    required this.recommendedSports,
    required this.sportCategories,
  });

  factory SportsData.fromJson(Map<String, dynamic> json) {
    return SportsData(
      recommendedSports: (json['recommended_sports'] as List<dynamic>?)
          ?.map((item) => SportModel.fromJson(item as Map<String, dynamic>))
          .toList() ?? [],
      sportCategories: (json['sport_categories'] as List<dynamic>?)
          ?.map((item) => SportCategory.fromJson(item as Map<String, dynamic>))
          .toList() ?? [],
    );
  }

  Map<String, dynamic> toJson() {
    return {
      'recommended_sports': recommendedSports.map((sport) => sport.toJson()).toList(),
      'sport_categories': sportCategories.map((category) => category.toJson()).toList(),
    };
  }
}
