import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_unity_widget/flutter_unity_widget.dart';
import '../services/unity_data_service.dart';

/// Unity运动展示组件状态
enum UnityViewerState {
  loading,    // 加载中
  ready,      // 就绪
  error,      // 错误
  uninitialized, // 未初始化
}

/// Unity运动展示组件
/// 提供Unity场景嵌入、加载状态、错误处理和全屏切换功能
class UnityMotionViewer extends StatefulWidget {
  /// 是否启用全屏模式
  final bool fullscreen;
  
  /// 是否在Widget销毁时卸载Unity
  final bool unloadOnDispose;
  
  /// 是否立即运行Unity
  final bool runImmediately;
  
  /// 占位Widget
  final Widget? placeholder;
  
  /// 高度（非全屏模式下）
  final double? height;
  
  /// 宽度（非全屏模式下）
  final double? width;
  
  /// 边框圆角
  final BorderRadius? borderRadius;
  
  /// 是否显示控制栏
  final bool showControls;
  
  /// Unity就绪回调
  final VoidCallback? onUnityReady;
  
  /// Unity消息回调
  final void Function(dynamic)? onUnityMessage;
  
  /// Unity错误回调
  final void Function(String)? onError;
  
  /// Unity场景加载回调
  final void Function(SceneLoaded)? onSceneLoaded;

  const UnityMotionViewer({
    super.key,
    this.fullscreen = false,
    this.unloadOnDispose = false,
    this.runImmediately = true,
    this.placeholder,
    this.height = 200,
    this.width,
    this.borderRadius,
    this.showControls = true,
    this.onUnityReady,
    this.onUnityMessage,
    this.onError,
    this.onSceneLoaded,
  });

  @override
  State<UnityMotionViewer> createState() => UnityMotionViewerState();
}

class UnityMotionViewerState extends State<UnityMotionViewer> {
  final UnityDataService _unityService = UnityDataService();
  
  UnityWidgetController? _controller;
  UnityViewerState _state = UnityViewerState.loading;
  String? _errorMessage;
  bool _isFullscreen = false;
  
  @override
  void initState() {
    super.initState();
    _isFullscreen = widget.fullscreen;
    _unityService.setLoading(true);
  }

  @override
  void dispose() {
    if (widget.unloadOnDispose) {
      _unityService.unload();
    }
    _unityService.clearController();
    super.dispose();
  }

  /// 获取当前状态
  UnityViewerState get state => _state;
  
  /// 获取错误信息
  String? get errorMessage => _errorMessage;
  
  /// 是否全屏
  bool get isFullscreen => _isFullscreen;
  
  /// 获取Unity服务
  UnityDataService get unityService => _unityService;

  /// 切换全屏模式
  void toggleFullscreen() {
    setState(() {
      _isFullscreen = !_isFullscreen;
    });
  }

  /// 设置全屏模式
  void setFullscreen(bool fullscreen) {
    setState(() {
      _isFullscreen = fullscreen;
    });
  }

  /// 重新加载Unity
  Future<void> reload() async {
    setState(() {
      _state = UnityViewerState.loading;
      _errorMessage = null;
    });
    _unityService.setLoading(true);
    _unityService.setError(null);
    
    // Unity Widget会自动重新创建
  }

  /// 发送姿态数据
  Future<bool> sendPostureData(Map<String, dynamic> data) async {
    if (_state != UnityViewerState.ready) {
      return false;
    }
    return _unityService.postJsonMessage(
      UnityDataService.gameObjectName,
      UnityDataService.updatePostureMethod,
      data,
    );
  }

  /// 发送姿态数据JSON字符串
  Future<bool> sendPostureJsonString(String jsonString) async {
    if (_state != UnityViewerState.ready) {
      return false;
    }
    return _unityService.sendPostureJsonString(jsonString);
  }

  /// 发送轨迹数据
  Future<bool> sendTrajectoryData(List<Map<String, dynamic>> data) async {
    if (_state != UnityViewerState.ready) {
      return false;
    }
    return _unityService.sendTrajectoryData(data);
  }

  /// 从文件加载并发送
  Future<bool> loadAndSendFromFile(String filePath) async {
    if (_state != UnityViewerState.ready) {
      return false;
    }
    return _unityService.loadAndSendFromFile(filePath);
  }

  void _onUnityCreated(UnityWidgetController controller) {
    _controller = controller;
    _unityService.setController(controller);
    
    setState(() {
      _state = UnityViewerState.ready;
      _errorMessage = null;
    });
    
    widget.onUnityReady?.call();
    debugPrint('UnityMotionViewer: Unity创建成功');
  }

  void _onUnityMessage(dynamic message) {
    debugPrint('UnityMotionViewer: 收到Unity消息: $message');
    widget.onUnityMessage?.call(message);
  }

  void _onUnitySceneLoaded(SceneLoaded? scene) {
    if (scene == null) return;
    debugPrint('UnityMotionViewer: 场景加载完成: ${scene.name}');
    widget.onSceneLoaded?.call(scene);
  }

  void _onUnityError(String error) {
    setState(() {
      _state = UnityViewerState.error;
      _errorMessage = error;
    });
    _unityService.setError(error);
    widget.onError?.call(error);
    debugPrint('UnityMotionViewer: 错误 - $error');
  }

  @override
  Widget build(BuildContext context) {
    // 全屏模式
    if (_isFullscreen) {
      return _buildFullscreenView();
    }
    
    // 嵌入模式
    return _buildEmbeddedView();
  }

  /// 构建嵌入视图
  Widget _buildEmbeddedView() {
    return Container(
      width: widget.width,
      height: widget.height,
      decoration: BoxDecoration(
        color: Colors.black,
        borderRadius: widget.borderRadius ?? BorderRadius.circular(12),
        border: Border.all(color: Colors.grey.withOpacity(0.3)),
      ),
      child: ClipRRect(
        borderRadius: widget.borderRadius ?? BorderRadius.circular(12),
        child: Stack(
          children: [
            _buildUnityWidget(),
            _buildOverlay(),
            if (widget.showControls) _buildControlBar(),
          ],
        ),
      ),
    );
  }

  /// 构建全屏视图
  Widget _buildFullscreenView() {
    return Scaffold(
      backgroundColor: Colors.black,
      body: Stack(
        children: [
          _buildUnityWidget(),
          _buildOverlay(),
          // 全屏关闭按钮
          Positioned(
            top: MediaQuery.of(context).padding.top + 8,
            left: 8,
            child: SafeArea(
              child: Material(
                color: Colors.black54,
                borderRadius: BorderRadius.circular(24),
                child: InkWell(
                  borderRadius: BorderRadius.circular(24),
                  onTap: () => setFullscreen(false),
                  child: const Padding(
                    padding: EdgeInsets.all(12),
                    child: Icon(
                      Icons.arrow_back,
                      color: Colors.white,
                      size: 24,
                    ),
                  ),
                ),
              ),
            ),
          ),
          // 控制栏
          if (widget.showControls)
            Positioned(
              bottom: MediaQuery.of(context).padding.bottom + 8,
              left: 0,
              right: 0,
              child: _buildControlBar(dark: true),
            ),
        ],
      ),
    );
  }

  /// 构建Unity Widget
  Widget _buildUnityWidget() {
    // Web平台特殊处理
    if (kIsWeb) {
      return UnityWidget(
        onUnityCreated: _onUnityCreated,
        onUnityMessage: _onUnityMessage,
        onUnitySceneLoaded: _onUnitySceneLoaded,
        fullscreen: false,
        runImmediately: widget.runImmediately,
        unloadOnDispose: widget.unloadOnDispose,
      );
    }
    
    // 移动端
    return UnityWidget(
      onUnityCreated: _onUnityCreated,
      onUnityMessage: _onUnityMessage,
      onUnitySceneLoaded: _onUnitySceneLoaded,
      fullscreen: false,
      runImmediately: widget.runImmediately,
      unloadOnDispose: widget.unloadOnDispose,
    );
  }

  /// 构建覆盖层（加载和错误状态）
  Widget _buildOverlay() {
    if (_state == UnityViewerState.ready) {
      return const SizedBox.shrink();
    }
    
    return Container(
      color: Colors.black87,
      child: Center(
        child: _buildStateContent(),
      ),
    );
  }

  /// 构建状态内容
  Widget _buildStateContent() {
    switch (_state) {
      case UnityViewerState.loading:
        return Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const CircularProgressIndicator(
              color: Colors.pinkAccent,
            ),
            const SizedBox(height: 16),
            Text(
              '正在加载3D场景...',
              style: TextStyle(
                color: Colors.grey[400],
                fontSize: 14,
              ),
            ),
          ],
        );
        
      case UnityViewerState.error:
        return Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(
              Icons.error_outline,
              color: Colors.red[400],
              size: 48,
            ),
            const SizedBox(height: 16),
            Text(
              '加载失败',
              style: TextStyle(
                color: Colors.red[400],
                fontSize: 16,
                fontWeight: FontWeight.bold,
              ),
            ),
            const SizedBox(height: 8),
            Text(
              _errorMessage ?? '未知错误',
              style: TextStyle(
                color: Colors.grey[400],
                fontSize: 12,
              ),
              textAlign: TextAlign.center,
            ),
            const SizedBox(height: 16),
            ElevatedButton.icon(
              onPressed: reload,
              icon: const Icon(Icons.refresh),
              label: const Text('重试'),
              style: ElevatedButton.styleFrom(
                backgroundColor: Colors.pinkAccent,
                foregroundColor: Colors.white,
              ),
            ),
          ],
        );
        
      case UnityViewerState.uninitialized:
        return Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(
              Icons.view_in_ar,
              color: Colors.grey[400],
              size: 48,
            ),
            const SizedBox(height: 16),
            Text(
              '3D场景未初始化',
              style: TextStyle(
                color: Colors.grey[400],
                fontSize: 14,
              ),
            ),
          ],
        );
        
      case UnityViewerState.ready:
        return const SizedBox.shrink();
    }
  }

  /// 构建控制栏
  Widget _buildControlBar({bool dark = false}) {
    final bgColor = dark ? Colors.black54 : Colors.white.withOpacity(0.9);
    final iconColor = dark ? Colors.white : Colors.grey[700];
    
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      decoration: BoxDecoration(
        color: bgColor,
        borderRadius: BorderRadius.circular(8),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          // 全屏按钮
          _buildControlButton(
            icon: _isFullscreen ? Icons.fullscreen_exit : Icons.fullscreen,
            label: _isFullscreen ? '退出全屏' : '全屏',
            color: iconColor,
            onPressed: toggleFullscreen,
          ),
          const SizedBox(width: 8),
          // 重置按钮
          _buildControlButton(
            icon: Icons.refresh,
            label: '重置',
            color: iconColor,
            onPressed: _state == UnityViewerState.ready ? reload : null,
          ),
          const SizedBox(width: 8),
          // 状态指示
          Container(
            padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
            decoration: BoxDecoration(
              color: _state == UnityViewerState.ready 
                  ? Colors.green.withOpacity(0.2)
                  : Colors.orange.withOpacity(0.2),
              borderRadius: BorderRadius.circular(12),
            ),
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                Container(
                  width: 8,
                  height: 8,
                  decoration: BoxDecoration(
                    color: _state == UnityViewerState.ready 
                        ? Colors.green
                        : Colors.orange,
                    shape: BoxShape.circle,
                  ),
                ),
                const SizedBox(width: 4),
                Text(
                  _state == UnityViewerState.ready ? '就绪' : '加载中',
                  style: TextStyle(
                    fontSize: 12,
                    color: _state == UnityViewerState.ready 
                        ? Colors.green[700]
                        : Colors.orange[700],
                  ),
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  /// 构建控制按钮
  Widget _buildControlButton({
    required IconData icon,
    required String label,
    Color? color,
    VoidCallback? onPressed,
  }) {
    return Material(
      color: Colors.transparent,
      child: InkWell(
        borderRadius: BorderRadius.circular(8),
        onTap: onPressed,
        child: Padding(
          padding: const EdgeInsets.all(8),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              Icon(icon, color: onPressed == null ? Colors.grey : color, size: 20),
              Text(
                label,
                style: TextStyle(
                  fontSize: 10,
                  color: onPressed == null ? Colors.grey : color,
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

/// Unity运动展示卡片
/// 包含标题和控制按钮的完整卡片
class UnityMotionCard extends StatelessWidget {
  /// 标题
  final String title;
  
  /// Unity组件
  final UnityMotionViewer viewer;
  
  /// 是否显示标题栏
  final bool showTitle;
  
  /// 额外操作按钮
  final List<Widget>? actions;

  const UnityMotionCard({
    super.key,
    this.title = '3D运动展示',
    required this.viewer,
    this.showTitle = true,
    this.actions,
  });

  @override
  Widget build(BuildContext context) {
    return Card(
      elevation: 4,
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(16),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          if (showTitle)
            Padding(
              padding: const EdgeInsets.all(16),
              child: Row(
                children: [
                  Container(
                    padding: const EdgeInsets.all(8),
                    decoration: BoxDecoration(
                      gradient: const LinearGradient(
                        colors: [Color(0xfffbc2eb), Color(0xFFa6c1ee)],
                      ),
                      borderRadius: BorderRadius.circular(8),
                    ),
                    child: const Icon(
                      Icons.view_in_ar,
                      color: Colors.white,
                      size: 20,
                    ),
                  ),
                  const SizedBox(width: 12),
                  Expanded(
                    child: Text(
                      title,
                      style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.bold,
                      ),
                    ),
                  ),
                  if (actions != null) ...actions!,
                ],
              ),
            ),
          Padding(
            padding: showTitle 
                ? const EdgeInsets.fromLTRB(16, 0, 16, 16)
                : const EdgeInsets.all(16),
            child: viewer,
          ),
        ],
      ),
    );
  }
}
