# Unity 接口文档

## 概述

本文档描述了 Vibrant Motion 项目中 Flutter 与 Unity 之间的数据通信接口规范。通过 `flutter_unity_widget` 插件实现跨平台 Unity 集成，支持 Android、iOS、Web 和 Windows 平台。

---

## 目录

- [架构概述](#架构概述)
- [通信机制](#通信机制)
- [数据格式](#数据格式)
- [API 接口](#api-接口)
- [Unity 端实现](#unity-端实现)
- [Flutter 端实现](#flutter-端实现)
- [错误处理](#错误处理)
- [示例代码](#示例代码)
- [常见问题](#常见问题)

---

## 架构概述

```
┌─────────────────────────────────────────────────────────┐
│                    Flutter 应用层                        │
├─────────────────────────────────────────────────────────┤
│  MySportsAnalysisPage  │  MySportsRecordPage            │
│         ↓              │         ↓                       │
│  UnityMotionViewer     │  UnityMotionViewer             │
│         ↓              │         ↓                       │
├─────────────────────────────────────────────────────────┤
│                  UnityDataService                       │
│         (数据序列化、状态管理、通信封装)                    │
├─────────────────────────────────────────────────────────┤
│               flutter_unity_widget 插件                  │
├─────────────────────────────────────────────────────────┤
│          Platform Channel (MethodChannel)               │
├─────────────────────────────────────────────────────────┤
│                    Unity 引擎                           │
│  ┌─────────────────┐    ┌─────────────────┐            │
│  │ UnityMessage    │───▶│ SkeletonController│           │
│ │ Manager          │    │ (姿态数据处理)    │           │
│  └─────────────────┘    └─────────────────┘            │
└─────────────────────────────────────────────────────────┘
```

---

## 通信机制

### Flutter → Unity 通信

通过 `postMessage` 方法发送消息到 Unity：

```dart
// 发送字符串消息
controller.postMessage(String gameObject, String methodName, String message);

// 发送 JSON 消息
controller.postJsonMessage(String gameObject, String methodName, Map<String, dynamic> message);
```

**参数说明：**
| 参数 | 类型 | 说明 |
|------|------|------|
| gameObject | String | Unity 场景中的游戏对象名称 |
| methodName | String | 游戏对象脚本中的方法名 |
| message | String/Map | 要发送的消息内容 |

### Unity → Flutter 通信

Unity 通过 `UnityMessageManager` 向 Flutter 发送消息：

```csharp
UnityMessageManager.Instance.SendMessageToFlutter(string message);
// 或使用结构化消息
UnityMessageManager.Instance.SendMessageToFlutter(new UnityMessage {
    name = "messageName",
    data = JObject.FromObject(new { key = value }),
    callBack = (response) => { /* 处理回调 */ }
});
```

---

## 数据格式

### 姿态数据格式 (PostureData)

Unity 期望的姿态数据 JSON 格式：

```json
{
  "t": 1704067200000,     // 时间戳 (毫秒)
  "j": [                   // 骨骼数据数组
    // 每个骨骼 8 个元素: [px, py, pz, qx, qy, qz, qw, confidence]
    0.0, 0.0, 0.0,        // 位置 (x, y, z)
    0.0, 0.0, 0.0, 1.0,   // 四元数旋转 (qx, qy, qz, qw)
    1.0,                   // 置信度
    
    // 更多骨骼数据...
  ]
}
```

**数据说明：**
- `t`: Unix 时间戳（毫秒级）
- `j`: 扁平化的骨骼数据数组，每个骨骼包含：
  - 位置 (px, py, pz): 相对位置坐标
  - 四元数 (qx, qy, qz, qw): 旋转表示
  - 置信度: 数据可信度 (0.0 - 1.0)

### 骨骼映射索引

```csharp
// SkeletonController.cs 中定义的骨骼映射
HumanBodyBones[] boneMapping = {
    HumanBodyBones.Hips,           // Index 0 - 髋部
    HumanBodyBones.Spine,          // Index 1 - 脊柱
    HumanBodyBones.RightUpperArm,  // Index 2 - 右上臂
    HumanBodyBones.RightLowerArm,  // Index 3 - 右前臂
    HumanBodyBones.LeftUpperArm,   // Index 4 - 左上臂
    HumanBodyBones.LeftLowerArm,   // Index 5 - 左前臂
    HumanBodyBones.RightUpperLeg,  // Index 6 - 右大腿
    HumanBodyBones.RightLowerLeg,  // Index 7 - 右小腿
    HumanBodyBones.LeftUpperLeg,   // Index 8 - 左大腿
    HumanBodyBones.LeftLowerLeg    // Index 9 - 左小腿
};
```

### 轨迹数据格式 (TrajectoryData)

用于批量发送运动轨迹：

```json
{
  "type": "trajectory",
  "data": [
    { "t": 1000, "j": [...] },
    { "t": 1001, "j": [...] },
    { "t": 1002, "j": [...] }
  ]
}
```

### 传感器数据映射

MPU9250 传感器数据到 Unity 格式的转换：

| 传感器字段 | Unity 字段 | 转换公式 |
|-----------|-----------|---------|
| pitch (度) | qx, qy, qz, qw | 欧拉角 → 四元数 |
| roll (度) | qx, qy, qz, qw | 欧拉角 → 四元数 |
| yaw (度) | qx, qy, qz, qw | 欧拉角 → 四元数 |
| accelX/Y/Z (mg) | px, py, pz | 可选位置映射 |

---

## API 接口

### UnityDataService (Flutter)

```dart
class UnityDataService {
  /// 单例实例
  static final UnityDataService _instance = UnityDataService._internal();
  
  /// Unity 游戏对象名称
  static const String gameObjectName = 'SkeletonController';
  
  /// Unity 方法名
  static const String updatePostureMethod = 'UpdatePosture';

  /// 设置 Unity Controller
  void setController(UnityWidgetController controller);
  
  /// 清除 Controller
  void clearController();
  
  /// 发送消息到 Unity
  Future<bool> postMessage(String gameObject, String methodName, String message);
  
  /// 发送 JSON 消息
  Future<bool> postJsonMessage(String gameObject, String methodName, Map<String, dynamic> message);
  
  /// 发送单个姿态数据
  Future<bool> sendPostureData(MPU9250Data data);
  
  /// 发送姿态数据 JSON 字符串
  Future<bool> sendPostureJsonString(String jsonString);
  
  /// 发送运动轨迹数据
  Future<bool> sendTrajectoryData(List<Map<String, dynamic>> trajectoryData);
  
  /// 从文件加载并发送数据
  Future<bool> loadAndSendFromFile(String filePath);
  
  /// 暂停 Unity
  Future<void> pause();
  
  /// 恢复 Unity
  Future<void> resume();
  
  /// 卸载 Unity
  Future<void> unload();
  
  /// 检查是否就绪
  Future<bool?> isReady();
  
  /// 检查是否已加载
  Future<bool?> isLoaded();
}
```

### UnityMotionViewer (Flutter Widget)

```dart
class UnityMotionViewer extends StatefulWidget {
  /// 是否启用全屏模式
  final bool fullscreen;
  
  /// 是否在销毁时卸载
  final bool unloadOnDispose;
  
  /// 是否立即运行
  final bool runImmediately;
  
  /// 高度（非全屏）
  final double? height;
  
  /// 宽度（非全屏）
  final double? width;
  
  /// 边框圆角
  final BorderRadius? borderRadius;
  
  /// 是否显示控制栏
  final bool showControls;
  
  /// Unity 就绪回调
  final VoidCallback? onUnityReady;
  
  /// Unity 消息回调
  final void Function(dynamic)? onUnityMessage;
  
  /// 错误回调
  final void Function(String)? onError;
  
  /// 场景加载回调
  final void Function(SceneLoaded)? onSceneLoaded;

  // 状态访问
  UnityViewerState get state;
  String? get errorMessage;
  bool get isFullscreen;
  UnityDataService get unityService;

  // 方法
  void toggleFullscreen();
  void setFullscreen(bool fullscreen);
  Future<void> reload();
  Future<bool> sendPostureData(Map<String, dynamic> data);
  Future<bool> sendPostureJsonString(String jsonString);
  Future<bool> sendTrajectoryData(List<Map<String, dynamic>> data);
  Future<bool> loadAndSendFromFile(String filePath);
}
```

---

## Unity 端实现

### SkeletonController.cs

```csharp
using UnityEngine;
using System;

[Serializable]
public class PostureData
{
    public long t;        // 时间戳
    public float[] j;     // 骨骼数据数组
}

public class SkeletonController : MonoBehaviour
{
    private Animator animator;
    private Transform[] boneTransforms;
    
    // 骨骼映射
    private readonly HumanBodyBones[] boneMapping = new HumanBodyBones[]
    {
        HumanBodyBones.Hips,
        HumanBodyBones.Spine,
        HumanBodyBones.RightUpperArm,
        HumanBodyBones.RightLowerArm,
        HumanBodyBones.LeftUpperArm,
        HumanBodyBones.LeftLowerArm,
        HumanBodyBones.RightUpperLeg,
        HumanBodyBones.RightLowerLeg,
        HumanBodyBones.LeftUpperLeg,
        HumanBodyBones.LeftLowerLeg
    };

    void Start()
    {
        animator = GetComponent<Animator>();
        boneTransforms = new Transform[boneMapping.Length];
        
        for (int i = 0; i < boneMapping.Length; i++)
        {
            boneTransforms[i] = animator.GetBoneTransform(boneMapping[i]);
        }
    }

    /// <summary>
    /// 接收 Flutter 发送的 JSON 姿态数据
    /// </summary>
    public void UpdatePosture(string jsonString)
    {
        try
        {
            PostureData data = JsonUtility.FromJson<PostureData>(jsonString);
            
            if (data == null || data.j == null) return;
            
            int elementsPerBone = 8;
            int boneCount = Mathf.Min(
                data.j.Length / elementsPerBone,
                boneTransforms.Length
            );
            
            for (int i = 0; i < boneCount; i++)
            {
                if (boneTransforms[i] != null)
                {
                    int start = i * elementsPerBone;
                    
                    if (start + 6 < data.j.Length)
                    {
                        float qx = data.j[start + 3];
                        float qy = data.j[start + 4];
                        float qz = data.j[start + 5];
                        float qw = data.j[start + 6];
                        
                        boneTransforms[i].localRotation = new Quaternion(qx, qy, qz, qw);
                    }
                }
            }
        }
        catch (Exception e)
        {
            Debug.LogError("解析姿态数据失败: " + e.Message);
        }
    }
}
```

### UnityMessageManager.cs

```csharp
namespace FlutterUnityIntegration
{
    public class UnityMessageManager : SingletonMonoBehaviour<UnityMessageManager>
    {
        public const string MessagePrefix = "@UnityMessage@";
        
        public delegate void MessageDelegate(string message);
        public event MessageDelegate OnMessage;
        
        public delegate void MessageHandlerDelegate(MessageHandler handler);
        public event MessageHandlerDelegate OnFlutterMessage;
        
        public void SendMessageToFlutter(string message)
        {
            NativeAPI.SendMessageToFlutter(message);
        }
        
        public void SendMessageToFlutter(UnityMessage message)
        {
            // 发送结构化消息
        }
    }
}
```

---

## Flutter 端实现

### 基本使用

```dart
import 'package:flutter/material.dart';
import 'widgets/unity_motion_viewer.dart';
import 'services/unity_data_service.dart';

class MotionDisplayPage extends StatefulWidget {
  @override
  State<MotionDisplayPage> createState() => _MotionDisplayPageState();
}

class _MotionDisplayPageState extends State<MotionDisplayPage> {
  final GlobalKey<UnityMotionViewerState> _unityKey = GlobalKey();
  
  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: Text('运动展示')),
      body: UnityMotionViewer(
        key: _unityKey,
        height: 300,
        onUnityReady: () {
          print('Unity 就绪');
        },
        onError: (error) {
          print('Unity 错误: $error');
        },
      ),
      floatingActionButton: FloatingActionButton(
        onPressed: _sendTestData,
        child: Icon(Icons.send),
      ),
    );
  }
  
  void _sendTestData() async {
    final success = await _unityKey.currentState?.sendTrajectoryData([
      {'t': 1000, 'j': [0, 0, 0, 0, 0, 0, 1, 1]},
      {'t': 1001, 'j': [0, 0.1, 0, 0.1, 0, 0, 0.99, 1]},
    ]);
    
    print('发送结果: $success');
  }
}
```

### 从文件加载数据

```dart
Future<void> loadFromFile(String path) async {
  final unityService = UnityDataService();
  
  // 检查 Unity 是否就绪
  if (!unityService.isInitialized) {
    print('Unity 未初始化');
    return;
  }
  
  // 发送数据
  final success = await unityService.loadAndSendFromFile(path);
  
  if (success) {
    print('数据发送成功');
  } else {
    print('数据发送失败: ${unityService.lastError}');
  }
}
```

---

## 错误处理

### 错误类型

| 错误类型 | 说明 | 处理方式 |
|---------|------|---------|
| Unity未初始化 | Controller 为 null | 显示加载状态，等待初始化 |
| 发送消息失败 | postMessage 抛出异常 | 显示错误提示，提供重试选项 |
| 文件格式错误 | JSON/CSV 解析失败 | 显示格式错误提示 |
| 数据为空 | 解析后无有效数据 | 提示用户检查数据内容 |

### 错误处理示例

```dart
void _handleUnityError(String error) {
  setState(() {
    _state = UnityViewerState.error;
    _errorMessage = error;
  });
  
  // 记录日志
  debugPrint('Unity Error: $error');
  
  // 显示用户提示
  ScaffoldMessenger.of(context).showSnackBar(
    SnackBar(
      content: Text('3D场景加载失败: $error'),
      action: SnackBarAction(
        label: '重试',
        onPressed: () => _unityKey.currentState?.reload(),
      ),
    ),
  );
}
```

---

## 示例代码

### 完整的页面集成示例

```dart
import 'package:flutter/material.dart';
import 'widgets/unity_motion_viewer.dart';
import 'services/unity_data_service.dart';
import 'package:file_picker/file_picker.dart';

class SportsMotionPage extends StatefulWidget {
  @override
  State<SportsMotionPage> createState() => _SportsMotionPageState();
}

class _SportsMotionPageState extends State<SportsMotionPage> {
  final GlobalKey<UnityMotionViewerState> _unityKey = GlobalKey();
  bool _unityReady = false;
  
  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: Text('运动轨迹展示'),
        actions: [
          IconButton(
            icon: Icon(Icons.folder_open),
            onPressed: _pickFile,
          ),
        ],
      ),
      body: Column(
        children: [
          // Unity 展示区域
          UnityMotionViewer(
            key: _unityKey,
            height: 300,
            onUnityReady: () {
              setState(() => _unityReady = true);
            },
          ),
          
          // 状态指示
          Padding(
            padding: EdgeInsets.all(16),
            child: Row(
              children: [
                Icon(
                  _unityReady ? Icons.check_circle : Icons.pending,
                  color: _unityReady ? Colors.green : Colors.orange,
                ),
                SizedBox(width: 8),
                Text(_unityReady ? 'Unity 就绪' : '正在加载...'),
              ],
            ),
          ),
        ],
      ),
    );
  }
  
  Future<void> _pickFile() async {
    if (!_unityReady) {
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text('请等待 Unity 初始化完成')),
      );
      return;
    }
    
    final result = await FilePicker.platform.pickFiles(
      type: FileType.custom,
      allowedExtensions: ['json', 'csv'],
    );
    
    if (result != null && result.files.single.path != null) {
      await _unityKey.currentState?.loadAndSendFromFile(result.files.single.path!);
    }
  }
}
```

---

## 常见问题

### Q1: Unity 显示黑屏

**可能原因：**
- Unity 场景未正确导出
- Android/iOS 原生集成配置缺失
- 设备不支持 OpenGL ES 3.0

**解决方案：**
1. 检查 Unity 导出配置
2. 确认 `android/unityLibrary` 目录存在
3. 检查 `build.gradle` 中的 Unity 依赖配置

### Q2: 消息发送无响应

**可能原因：**
- GameObject 名称不匹配
- 方法名拼写错误
- Unity 未完成初始化

**解决方案：**
```dart
// 发送前检查
final isReady = await _unityService.isReady();
if (isReady != true) {
  print('Unity 未就绪');
  return;
}

// 确认名称正确
await _unityService.postMessage(
  'SkeletonController',  // 必须与 Unity 中的 GameObject 名称一致
  'UpdatePosture',       // 必须与 Unity 脚本中的方法名一致
  jsonString,
);
```

### Q3: 数据格式转换问题

**可能原因：**
- 坐标系不一致
- 四元数顺序差异 (Unity: xyzw, 某些库: wxyz)
- 角度单位不一致 (度/弧度)

**解决方案：**
```dart
// 欧拉角转四元数时确保使用弧度
List<double> eulerToQuaternion(double pitch, double roll, double yaw) {
  // 先转换为弧度
  pitch = pitch * 3.14159 / 180.0;
  roll = roll * 3.14159 / 180.0;
  yaw = yaw * 3.14159 / 180.0;
  
  // 计算...
}
```

### Q4: Android 平台 Unity 重复加载

**解决方案：**
```dart
// 使用单例管理 Unity 状态
class UnityStateManager {
  static bool _isLoaded = false;
  
  static bool get isLoaded => _isLoaded;
  
  static void markLoaded() => _isLoaded = true;
  static void markUnloaded() => _isLoaded = false;
}

// 在 Widget 中
@override
void dispose() {
  if (widget.unloadOnDispose) {
    _unityService.unload();
    UnityStateManager.markUnloaded();
  }
  super.dispose();
}
```

---

## 更新日志

| 版本 | 日期 | 更新内容 |
|------|------|---------|
| 1.0.0 | 2026-04-06 | 初始版本，支持基本姿态数据传输 |
| 1.1.0 | 2026-04-06 | 添加轨迹数据支持，增加文件加载功能 |

---

## 相关文件

- Flutter Unity Service: `lib/services/unity_data_service.dart`
- Unity Motion Viewer: `lib/widgets/unity_motion_viewer.dart`
- My Sports Analysis Page: `lib/pages/my_sports_analysis_page.dart`
- My Sports Record Page: `lib/my_sports_record_page.dart`
- Unity Skeleton Controller: `unity/VibrantMotionUnity/Assets/Scripts/SkeletonController.cs`
- Unity Message Manager: `unity/VibrantMotionUnity/Assets/FlutterUnityIntegration/UnityMessageManager.cs`

---

## 参考资源

- [flutter_unity_widget 文档](https://pub.dev/packages/flutter_unity_widget)
- [Unity as a Library](https://docs.unity3d.com/Manual/UnityasaLibrary.html)
- [Unity HumanBodyBones 枚举](https://docs.unity3d.com/ScriptReference/HumanBodyBones.html)
