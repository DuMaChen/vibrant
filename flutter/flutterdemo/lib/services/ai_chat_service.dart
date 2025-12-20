import 'dart:convert';
import 'package:http/http.dart' as http;

class AiChatService {
  static const String _apiKey = String.fromEnvironment('ALIYUN_DASHSCOPE_API_KEY');
  static const String _baseUrl = 'https://dashscope.aliyuncs.com/compatible-mode/v1/chat/completions';

  static Future<String> sendMessage(String message) async {
    try {
      if (_apiKey.isEmpty) {
        return '未配置AI服务密钥，请通过 --dart-define=ALIYUN_DASHSCOPE_API_KEY=... 设置密钥后重试。';
      }

      final response = await http
          .post(
            Uri.parse(_baseUrl),
            headers: {
              'Content-Type': 'application/json',
              'Authorization': 'Bearer $_apiKey',
            },
            body: jsonEncode({
              'model': 'qwen-plus',
              'messages': [
                {
                  'role': 'system',
                  'content': '你是一个专业的运动健身助手，专门为用户提供运动建议、健身指导和健康咨询。请用简洁友好的语言回答用户问题。'
                },
                {
                  'role': 'user',
                  'content': message,
                }
              ],
              'max_tokens': 2500,
              'temperature': 0.7,
              'top_p': 0.8,
            }),
          )
          .timeout(const Duration(seconds: 20));

      if (response.statusCode == 200) {
        final data = jsonDecode(response.body);
        if (data['choices'] != null && 
            data['choices'].isNotEmpty && 
            data['choices'][0]['message'] != null &&
            data['choices'][0]['message']['content'] != null) {
          return data['choices'][0]['message']['content'].toString().trim();
        } else {
          return '抱歉，AI服务返回了异常响应，请稍后再试。';
        }
      } else {
        // 根据HTTP状态码返回具体错误信息
        return _handleHttpError(response.statusCode, response.body);
      }
    } catch (e) {
      return _handleException(e);
    }
  }

  // 处理HTTP错误状态码
  static String _handleHttpError(int statusCode, String responseBody) {
    switch (statusCode) {
      case 400:
        return '请求参数错误，请检查输入内容。';
      case 401:
        return 'API密钥无效，请联系管理员。';
      case 403:
        return '访问被拒绝，请检查权限设置。';
      case 429:
        return '请求过于频繁，请稍后再试。';
      case 500:
        return '服务器内部错误，请稍后重试。';
      case 503:
        return '服务暂时不可用，请稍后重试。';
      default:
        try {
          final errorData = jsonDecode(responseBody);
          if (errorData['error'] != null && errorData['error']['message'] != null) {
            return '服务错误：${errorData['error']['message']}';
          }
        } catch (_) {
          // 如果无法解析错误响应，返回通用错误信息
        }
        return '服务请求失败（状态码：$statusCode），请稍后再试。';
    }
  }

  // 处理异常
  static String _handleException(dynamic exception) {
    if (exception.toString().contains('SocketException') || 
        exception.toString().contains('TimeoutException')) {
      return '网络连接超时，请检查网络连接后重试。';
    } else if (exception.toString().contains('FormatException')) {
      return '数据格式错误，请稍后重试。';
    } else {
      return '发生未知错误：${exception.toString()}，请稍后重试。';
    }
  }

  // 流式调用方法（可选实现）
  static Stream<String> sendMessageStream(String message) async* {
    try {
      if (_apiKey.isEmpty) {
        yield '未配置AI服务密钥，请通过 --dart-define=ALIYUN_DASHSCOPE_API_KEY=... 设置密钥后重试。';
        return;
      }

      final request = http.Request('POST', Uri.parse(_baseUrl));
      request.headers.addAll({
        'Content-Type': 'application/json',
        'Authorization': 'Bearer $_apiKey',
      });
      
      request.body = jsonEncode({
        'model': 'qwen-plus',
        'messages': [
          {
            'role': 'system',
            'content': '你是一个专业的运动健身助手，专门为用户提供运动建议、健身指导和健康咨询。请用简洁友好的语言回答用户问题。'
          },
          {
            'role': 'user',
            'content': message,
          }
        ],
        'max_tokens': 500,
        'temperature': 0.7,
        'top_p': 0.8,
        'stream': true,
      });

      final streamedResponse = await request.send().timeout(const Duration(seconds: 20));
      
      if (streamedResponse.statusCode == 200) {
        await for (String chunk in streamedResponse.stream.transform(utf8.decoder)) {
          // 处理流式响应数据
          final lines = chunk.split('\n');
          for (String line in lines) {
            if (line.startsWith('data: ') && !line.contains('[DONE]')) {
              try {
                final jsonStr = line.substring(6); // 移除 "data: " 前缀
                final data = jsonDecode(jsonStr);
                if (data['choices'] != null && 
                    data['choices'].isNotEmpty && 
                    data['choices'][0]['delta'] != null &&
                    data['choices'][0]['delta']['content'] != null) {
                  yield data['choices'][0]['delta']['content'].toString();
                }
              } catch (_) {
                // 忽略解析错误的数据块
              }
            }
          }
        }
      } else {
        yield _handleHttpError(streamedResponse.statusCode, '');
      }
    } catch (e) {
      yield _handleException(e);
    }
  }
}
