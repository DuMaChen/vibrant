import 'dart:convert';
import 'package:http/http.dart' as http;
import 'package:shared_preferences/shared_preferences.dart';

// 自定义异常类
class ApiException implements Exception {
  final String message;
  final int? statusCode;

  ApiException(this.message, [this.statusCode]);

  @override
  String toString() => message;
}

class ApiService {
  // 默认服务器IP
  static const String _defaultServerIp = '192.168.3.18';
  static const String _defaultPort = '3000';
  
  // 存储Key
  static const String _tokenKey = 'jwt_token';
  static const String _serverIpKey = 'server_ip';
  
  // 缓存当前IP，避免频繁读取SharedPreferences
  static String? _cachedServerIp;
  
  // 获取服务器IP
  static Future<String> getServerIp() async {
    if (_cachedServerIp != null) {
      return _cachedServerIp!;
    }
    final prefs = await SharedPreferences.getInstance();
    _cachedServerIp = prefs.getString(_serverIpKey) ?? _defaultServerIp;
    return _cachedServerIp!;
  }
  
  // 设置服务器IP
  static Future<void> setServerIp(String ip) async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.setString(_serverIpKey, ip);
    _cachedServerIp = ip;
  }
  
  // 获取完整的基础URL
  static Future<String> getBaseUrl() async {
    final ip = await getServerIp();
    return 'http://$ip:$_defaultPort/api';
  }
  
  // 测试服务器连接
  static Future<Map<String, dynamic>> testConnection() async {
    try {
      final ip = await getServerIp();
      final url = 'http://$ip:$_defaultPort';
      final response = await http.get(
        Uri.parse(url),
      ).timeout(const Duration(seconds: 5));
      
      return {
        'success': response.statusCode == 200,
        'message': response.statusCode == 200 
            ? '连接成功' 
            : '服务器响应: ${response.statusCode}',
        'ip': ip,
      };
    } catch (e) {
      String errorMessage;
      if (e.toString().contains('TimeoutException') || 
          e.toString().contains('timed out')) {
        errorMessage = '连接超时，请检查IP地址是否正确';
      } else if (e.toString().contains('SocketException') ||
                 e.toString().contains('Connection refused')) {
        errorMessage = '无法连接到服务器，请检查服务器是否运行';
      } else {
        errorMessage = '连接失败: ${e.toString()}';
      }
      return {
        'success': false,
        'message': errorMessage,
        'ip': await getServerIp(),
      };
    }
  }

  // 获取 Token
  static Future<String?> getToken() async {
    final prefs = await SharedPreferences.getInstance();
    return prefs.getString(_tokenKey);
  }

  // 保存 Token
  static Future<void> saveToken(String token) async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.setString(_tokenKey, token);
  }

  // 清除 Token
  static Future<void> clearToken() async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.remove(_tokenKey);
  }

  // 通用 GET 请求
  static Future<dynamic> get(String endpoint, {bool useCache = true}) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    final cacheKey = 'api_cache_$endpoint';

    try {
      final response = await http.get(
        Uri.parse('$baseUrl$endpoint'),
        headers: {
          'Content-Type': 'application/json',
          if (token != null) 'Authorization': 'Bearer $token',
        },
      ).timeout(const Duration(seconds: 5));

      final result = _handleResponse(response);
      
      // 请求成功，保存数据到本地缓存
      if (useCache && result != null) {
        final prefs = await SharedPreferences.getInstance();
        await prefs.setString(cacheKey, json.encode(result));
      }

      return result;
    } catch (e) {
      // 发生网络错误或服务器错误(如数据库断开500)时，尝试读取缓存
      // 不缓存的异常情况: 401(未授权), 403(禁止), 404(未找到)
      bool shouldFallbackToCache = true;
      if (e is ApiException) {
        if (e.statusCode == 401 || e.statusCode == 403 || e.statusCode == 404) {
          shouldFallbackToCache = false;
        }
      }

      if (useCache && shouldFallbackToCache) {
        final prefs = await SharedPreferences.getInstance();
        final cachedData = prefs.getString(cacheKey);
        if (cachedData != null) {
          print('Network request failed for $endpoint, returning cached data. Error: $e');
          return json.decode(cachedData);
        }
      }

      // 如果没有缓存或不允许回退缓存，抛出原异常
      rethrow;
    }
  }

  // 通用 POST 请求
  static Future<dynamic> post(String endpoint, {Map<String, dynamic>? body}) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    final response = await http.post(
      Uri.parse('$baseUrl$endpoint'),
      headers: {
        'Content-Type': 'application/json',
        if (token != null) 'Authorization': 'Bearer $token',
      },
      body: body != null ? json.encode(body) : null,
    );

    return _handleResponse(response);
  }

  // 通用 PUT 请求
  static Future<dynamic> put(String endpoint, {Map<String, dynamic>? body}) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    final response = await http.put(
      Uri.parse('$baseUrl$endpoint'),
      headers: {
        'Content-Type': 'application/json',
        if (token != null) 'Authorization': 'Bearer $token',
      },
      body: body != null ? json.encode(body) : null,
    );

    return _handleResponse(response);
  }

  // 通用 DELETE 请求
  static Future<dynamic> delete(String endpoint) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    final response = await http.delete(
      Uri.parse('$baseUrl$endpoint'),
      headers: {
        'Content-Type': 'application/json',
        if (token != null) 'Authorization': 'Bearer $token',
      },
    );

    return _handleResponse(response);
  }

  // 下载文件请求
  static Future<http.Response> downloadFile(String endpoint) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    final response = await http.get(
      Uri.parse('$baseUrl$endpoint'),
      headers: {
        if (token != null) 'Authorization': 'Bearer $token',
      },
    );
    return response;
  }

  // 上传文件请求
  static Future<dynamic> uploadFile(String endpoint, String filePath, {Map<String, String>? fields}) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    var request = http.MultipartRequest('POST', Uri.parse('$baseUrl$endpoint'));
    
    if (token != null) {
      request.headers['Authorization'] = 'Bearer $token';
    }
    
    // 添加文件
    request.files.add(await http.MultipartFile.fromPath('file', filePath));
    
    // 添加其他字段
    if (fields != null) {
      request.fields.addAll(fields);
    }
    
    final streamedResponse = await request.send();
    final response = await http.Response.fromStream(streamedResponse);
    
    return _handleResponse(response);
  }

  // 处理响应
  static dynamic _handleResponse(http.Response response) {
    if (response.statusCode >= 200 && response.statusCode < 300) {
      if (response.body.isEmpty) return null;
      return json.decode(response.body);
    } else {
      String errorMessage = 'Request failed with status: ${response.statusCode}';
      try {
        final body = json.decode(response.body);
        if (body['message'] != null) {
          errorMessage = body['message'];
        }
      } catch (_) {}
      throw ApiException(errorMessage, response.statusCode);
    }
  }

  /// 获取运动分析汇总数据
  static Future<Map<String, dynamic>> getAnalysisSummary() async {
    return await get('/user/analysis/summary');
  }

  /// 获取首页运动分析数据
  static Future<Map<String, dynamic>> getHomeAnalysis() async {
    return await get('/user/analysis/home');
  }
}

