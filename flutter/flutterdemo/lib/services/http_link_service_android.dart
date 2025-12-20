// http_link_service_android.dart（Android 端实现）
import 'package:dio/dio.dart';
import 'http_link_service.dart';

class AndroidHttpLinkService implements HttpLinkService {
  late final Dio _dio;

  AndroidHttpLinkService() {
    _dio = Dio(BaseOptions(
      baseUrl: 'http://220.154.131.120:9080', // 指向Web端部署的服务器
      connectTimeout: const Duration(seconds: 5),
      receiveTimeout: const Duration(seconds: 10),
    ));
  }

  // 仅保留 Android 端需要的 sendToWeb 方法
  @override
  Future<Map<String, dynamic>> sendToWeb({required Map<String, dynamic> data}) async {
    try {
      final response = await _dio.post(
        '/api/link/android',
        data: data,
        options: Options(headers: {'X-Client-Type': 'android'}),
      );
      return response.data;
    } catch (e) {
      return {'code': 500, 'message': e.toString()};
    }
  }
}

HttpLinkService createHttpLinkService() => AndroidHttpLinkService();