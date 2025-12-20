// http_link_service.dart（公共接口）
import 'http_link_service_android.dart';

abstract class HttpLinkService {
  factory HttpLinkService() => createHttpLinkService();

  // 公共方法定义
  Future<Map<String, dynamic>> sendToWeb({required Map<String, dynamic> data});
}