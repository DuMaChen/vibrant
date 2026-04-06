import 'dart:convert';
import 'package:flutter/material.dart';
import 'package:flutter_unity_widget/flutter_unity_widget.dart';

class UnitySkeletonPage extends StatefulWidget {
  const UnitySkeletonPage({super.key});

  @override
  State<UnitySkeletonPage> createState() => _UnitySkeletonPageState();
}

class _UnitySkeletonPageState extends State<UnitySkeletonPage> {
  UnityWidgetController? _unityWidgetController;

  @override
  void dispose() {
    _unityWidgetController?.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('3D 骨架渲染'),
      ),
      body: Stack(
        children: [
          UnityWidget(
            onUnityCreated: _onUnityCreated,
            onUnityMessage: onUnityMessage,
            onUnitySceneLoaded: onUnitySceneLoaded,
            useAndroidViewSurface: false,
            borderRadius: const BorderRadius.all(Radius.circular(12)),
          ),
          Positioned(
            bottom: 20,
            left: 20,
            right: 20,
            child: ElevatedButton(
              onPressed: _testSendPosture,
              child: const Text('发送测试姿态数据'),
            ),
          ),
        ],
      ),
    );
  }

  // Unity 创建完成的回调
  void _onUnityCreated(controller) {
    _unityWidgetController = controller;
    print("Unity Widget Created!");
  }

  // 接收 Unity 发来的消息
  void onUnityMessage(message) {
    print('Received message from unity: ${message.toString()}');
  }

  // 场景加载完成
  void onUnitySceneLoaded(SceneLoaded? scene) {
    if (scene != null) {
      print('Received scene loaded from unity: ${scene.name}');
      print('Received scene loaded from unity buildIndex: ${scene.buildIndex}');
    } else {
      print('Received scene loaded from unity: null');
    }
  }

  // 测试发送数据到 Unity
  void _testSendPosture() {
    // 构造一条极简 JSON 数据，格式需要与 Unity 端的 C# 脚本匹配
    // 由于 Unity 的 JsonUtility 不支持二维数组，我们需要将其拍平（Flatten）为一维数组
    // 这里模拟 10 个骨骼点的数据，每个骨骼点包含 8 个数据: [px, py, pz, qx, qy, qz, qw, conf]
    final postureData = {
      't': DateTime.now().millisecondsSinceEpoch,
      'j': List.generate(10, (index) => [
        0.0, 0.0, 0.0,       // 位置 (在这个例子中 Unity 脚本主要用到了旋转)
        0.0, 0.0, 0.0, 1.0,  // 四元数 (默认旋转 0,0,0,1)
        1.0                  // 置信度
      ]).expand((element) => element).toList() // 拍平为一维数组
    };

    // 如果 Unity 已经准备好
    if (_unityWidgetController != null) {
      String jsonStr = jsonEncode(postureData);
      // 发送消息
      // 参数1：Unity 场景中的 GameObject 名字 (必须是 AvatarModel)
      // 参数2：挂载在 GameObject 上的 C# 脚本中的方法名 (必须是 UpdatePosture)
      // 参数3：要传递的字符串参数 (JSON)
      _unityWidgetController!.postMessage(
        'AvatarModel',
        'UpdatePosture',
        jsonStr,
      );
      print("发送数据到 Unity: $jsonStr");
    }
  }
}
