import 'dart:convert';
import 'package:http/http.dart' as http;
import 'package:shared_preferences/shared_preferences.dart';

class ApiService {
  // 默认服务器IP
  static const String _defaultServerIp = '192.168.10.7';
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
  static Future<dynamic> get(String endpoint) async {
    final token = await getToken();
    final baseUrl = await getBaseUrl();
    final response = await http.get(
      Uri.parse('$baseUrl$endpoint'),
      headers: {
        'Content-Type': 'application/json',
        if (token != null) 'Authorization': 'Bearer $token',
      },
    );

    return _handleResponse(response);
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
      throw Exception(errorMessage);
    }
  }
}

