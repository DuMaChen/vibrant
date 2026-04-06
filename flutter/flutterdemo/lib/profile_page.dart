import 'package:flutter/material.dart';
import 'package:flutterdemo/pages/my_sports_analysis_page.dart';
import 'package:flutterdemo/services/model_manager.dart';
import 'package:flutterdemo/services/user_data_service.dart';
import 'package:flutterdemo/services/auth_service.dart';
import 'package:flutterdemo/pages/favorites_page.dart';
import 'package:flutterdemo/pages/history_page.dart';
import 'package:flutterdemo/pages/about_page.dart';
import 'dart:io';
import 'package:image_picker/image_picker.dart';


class ProfilePage extends StatefulWidget {
  const ProfilePage({super.key});

  @override
  State<ProfilePage> createState() => _ProfilePageState();
}

class _ProfilePageState extends State<ProfilePage> {
  File? _image;
  final ImagePicker _picker = ImagePicker();
  String userName = "张三"; // 默认用户名
  final TextEditingController _nameController = TextEditingController();
  final ModelManager _modelManager = ModelManager();
  Map<String, dynamic> _modelInfo = {'loaded': false};

  @override
  void initState() {
    super.initState();
    _loadUserData();
    _initializeModel();
  }

  // 加载用户数据
  Future<void> _loadUserData() async {
    try {
      final userData = await UserDataService.getUserData();
      setState(() {
        userName = userData['userName'] ?? '张三';
        _nameController.text = userName;
        // 如果有头像路径，可以在这里加载
        final avatarPath = userData['avatar'];
        if (avatarPath != null && avatarPath.isNotEmpty) {
          _image = File(avatarPath);
        }
      });
    } catch (e) {
      print('加载用户数据失败: $e');
    }
  }

  // 初始化模型管理器
  Future<void> _initializeModel() async {
    try {
      await _modelManager.initialize();
      if (mounted) {
        setState(() {
           // _modelInfo = _modelManager.getModelInfo();
        });
      }
    } catch (e) {
      if (mounted) {
        _showToast('模型初始化失败: $e');
      }
    }
  }

  @override
  void dispose() {
    _nameController.dispose();
    _modelManager.dispose();
    super.dispose();
  }

  // 选择图片方法
  Future<void> _pickImage() async {
    final XFile? pickedFile = await _picker.pickImage(source: ImageSource.gallery);
    if (pickedFile != null) {
      setState(() {
        _image = File(pickedFile.path);
      });
      
      // 保存头像路径到用户数据
      await UserDataService.updateAvatar(pickedFile.path);
      _showToast('头像更新成功');
    }
  }

  // 编辑用户名方法
  void _editUserName() {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('编辑用户名'),
        content: TextField(
          controller: _nameController,
          decoration: const InputDecoration(
            hintText: '请输入新的用户名',
          ),
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text('取消'),
          ),
          TextButton(
            onPressed: () async {
              final newName = _nameController.text.trim();
              if (newName.isNotEmpty) {
                final success = await UserDataService.updateUserName(newName);
                if (success) {
                  setState(() {
                    userName = newName;
                  });
                  _showToast('用户名更新成功');
                } else {
                  _showToast('用户名更新失败');
                }
              }
              Navigator.pop(context);
            },
            child: const Text('确定'),
          ),
        ],
      ),
    );
  }

  // 显示提示信息
  void _showToast(String message) {
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(
        content: Text(message),
        duration: const Duration(seconds: 2),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      backgroundColor: Colors.grey[100],
      body: SafeArea(
        child: SingleChildScrollView(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              // 头像和用户名区域
              Container(
                padding: const EdgeInsets.all(20),
                decoration: BoxDecoration(
                  color: Colors.white,
                  boxShadow: [
                    BoxShadow(
                      color: Colors.grey.withOpacity(0.1),
                      spreadRadius: 1,
                      blurRadius: 5,
                      offset: const Offset(0, 3),
                    ),
                  ],
                ),
                child: Row(
                  children: [
                    // 圆形头像，支持点击上传
                    GestureDetector(
                      onTap: _pickImage,
                      child: CircleAvatar(
                        radius: 40,
                        backgroundColor: Colors.grey[200],
                        backgroundImage: _image != null ? FileImage(_image!) : null,
                        child: _image == null
                            ? const Icon(Icons.person, size: 40, color: Colors.grey)
                            : null,
                      ),
                    ),
                    const SizedBox(width: 20),
                    // 用户名显示区域
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Row(
                            children: [
                              Expanded(
                                child: Text(
                                  userName,
                                  style: const TextStyle(
                                    fontSize: 24,
                                    fontWeight: FontWeight.bold,
                                  ),
                                  overflow: TextOverflow.ellipsis,
                                ),
                              ),
                              IconButton(
                                icon: const Icon(Icons.edit, size: 20),
                                onPressed: _editUserName,
                              ),
                            ],
                          ),
                          const SizedBox(height: 5),
                          Text(
                            "点击头像更换",
                            style: TextStyle(
                              fontSize: 14,
                              color: Colors.grey[600],
                            ),
                          ),
                        ],
                      ),
                    ),
                  ],
                ),
              ),

              const SizedBox(height: 20),

              // 常用功能入口
              Container(
                padding: const EdgeInsets.symmetric(horizontal: 15, vertical: 10),
                decoration: BoxDecoration(
                  color: Colors.white,
                  borderRadius: BorderRadius.circular(10),
                  boxShadow: [
                    BoxShadow(
                      color: Colors.grey.withOpacity(0.1),
                      spreadRadius: 1,
                      blurRadius: 5,
                      offset: const Offset(0, 3),
                    ),
                  ],
                ),
                margin: const EdgeInsets.symmetric(horizontal: 15),
                child: Column(
                  children: [
                    _buildMenuItem(Icons.favorite, "我的收藏", () {
                      Navigator.push(
                        context,
                        MaterialPageRoute(builder: (context) => const FavoritesPage()),
                      );
                    }),
                    const Divider(height: 1),
                    _buildMenuItem(Icons.history, "浏览历史", () {
                      Navigator.push(
                        context,
                        MaterialPageRoute(builder: (context) => const HistoryPage()),
                      );
                    }),
                    const Divider(height: 1),
                    // 导航到我的运动页面 - 注释掉原功能，跳转到提示页面
                    // _buildMenuItem(Icons.fitness_center, "我的运动", () {
                    //   Navigator.push(
                    //     context,
                    //     MaterialPageRoute(builder: (context) => const MySportsRecordPage()),
                    //   );
                    // }),
                    _buildMenuItem(Icons.fitness_center, "我的运动", () {
                      Navigator.push(
                        context,
                        MaterialPageRoute(builder: (context) => const MySportsAnalysisPage()),
                      );
                    }),
                    const Divider(height: 1),
                    _buildMenuItem(Icons.star, "我的成就", () {}),
                  ],
                ),
              ),

              const SizedBox(height: 20),

              // 其他功能入口
              Container(
                padding: const EdgeInsets.symmetric(horizontal: 15, vertical: 10),
                decoration: BoxDecoration(
                  color: Colors.white,
                  borderRadius: BorderRadius.circular(10),
                  boxShadow: [
                    BoxShadow(
                      color: Colors.grey.withOpacity(0.1),
                      spreadRadius: 1,
                      blurRadius: 5,
                      offset: const Offset(0, 3),
                    ),
                  ],
                ),
                margin: const EdgeInsets.symmetric(horizontal: 15),
                child: Column(
                  children: [
                    _buildMenuItem(Icons.help_outline, "帮助中心", () {}),
                    const Divider(height: 1),
                    _buildMenuItem(Icons.feedback, "意见反馈", () {}),
                    const Divider(height: 1),
                    _buildMenuItem(Icons.info_outline, "关于我们", () {
                      Navigator.push(
                        context,
                        MaterialPageRoute(builder: (context) => const AboutPage()),
                      );
                    }),
                    const Divider(height: 1),
                    _buildMenuItem(Icons.logout, "退出登录", () {
                      _showLogoutDialog();
                    }),
                  ],
                ),
              ),

              const SizedBox(height: 20),

              // 模型管理功能入口
              Container(
                padding: const EdgeInsets.symmetric(horizontal: 15, vertical: 10),
                decoration: BoxDecoration(
                  color: Colors.white,
                  borderRadius: BorderRadius.circular(10),
                  boxShadow: [
                    BoxShadow(
                      color: Colors.grey.withOpacity(0.1),
                      spreadRadius: 1,
                      blurRadius: 5,
                      offset: const Offset(0, 3),
                    ),
                  ],
                ),
                margin: const EdgeInsets.symmetric(horizontal: 15),
                child: Column(
                  children: [
                    _buildMenuItem(Icons.model_training, "模型管理", _showModelManagementDialog),
                  ],
                ),
              ),

              const SizedBox(height: 20),

              // 设置功能入口（底部）
              Container(
                margin: const EdgeInsets.symmetric(horizontal: 15, vertical: 20),
                child: ElevatedButton(
                  onPressed: () {},
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Colors.white,
                    foregroundColor: Colors.black87,
                    padding: const EdgeInsets.symmetric(vertical: 15),
                    shape: RoundedRectangleBorder(
                      borderRadius: BorderRadius.circular(10),
                    ),
                    elevation: 1,
                  ),
                  child: const Row(
                    mainAxisAlignment: MainAxisAlignment.center,
                    children: [
                      Icon(Icons.settings),
                      SizedBox(width: 10),
                      Text("设置", style: TextStyle(fontSize: 16)),
                    ],
                  ),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }

  // 显示模型管理对话框
  void _showModelManagementDialog() {
    showDialog(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('模型管理'),
        content: SizedBox(
          width: double.maxFinite,
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              // 当前模型信息
              Container(
                padding: const EdgeInsets.all(12),
                decoration: BoxDecoration(
                  color: Colors.grey[100],
                  borderRadius: BorderRadius.circular(8),
                ),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    const Text(
                      '当前模型:',
                      style: TextStyle(fontWeight: FontWeight.bold),
                    ),
                    const SizedBox(height: 4),
                    Text(
                      _modelInfo['loaded'] 
                        ? _modelInfo['name'] ?? '未知模型'
                        : '未加载模型',
                      style: TextStyle(
                        color: _modelInfo['loaded'] ? Colors.green : Colors.red,
                      ),
                    ),
                    if (_modelInfo['loaded']) ...[
                      const SizedBox(height: 4),
                      Text(
                        '状态: 已加载',
                        style: TextStyle(
                          color: Colors.green[600],
                          fontSize: 12,
                        ),
                      ),
                    ],
                  ],
                ),
              ),
              const SizedBox(height: 16),
              
              // 操作按钮
              SizedBox(
                width: double.infinity,
                child: ElevatedButton.icon(
                  onPressed: _selectExternalModel,
                  icon: const Icon(Icons.file_upload),
                  label: const Text('选择外部模型'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Colors.blue,
                    foregroundColor: Colors.white,
                  ),
                ),
              ),
              const SizedBox(height: 8),
              SizedBox(
                width: double.infinity,
                child: ElevatedButton.icon(
                  onPressed: _resetToDefaultModel,
                  icon: const Icon(Icons.refresh),
                  label: const Text('重置为默认模型'),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Colors.orange,
                    foregroundColor: Colors.white,
                  ),
                ),
              ),
            ],
          ),
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context),
            child: const Text('关闭'),
          ),
        ],
      ),
    );
  }

  // 选择外部模型
  Future<void> _selectExternalModel() async {
    // try {
    //   _showToast('正在选择模型文件...\n请选择 .tflite 格式的文件');
    //   bool success = await _modelManager.selectAndLoadExternalModel();
    //
    //   if (success) {
    //     if (mounted) {
    //       setState(() {
    //         _modelInfo = _modelManager.getModelInfo();
    //       });
    //       _showToast('模型加载成功！');
    //       Navigator.pop(context); // 关闭对话框
    //     }
    //   } else {
    //     if (mounted) {
    //       _showToast('未选择模型文件');
    //     }
    //   }
    // } catch (e) {
    //   if (mounted) {
    //     String errorMessage = e.toString();
    //     if (errorMessage.contains('无效的文件格式')) {
    //       _showToast('请选择 .tflite 格式的模型文件');
    //     } else if (errorMessage.contains('无效的 TensorFlow Lite 模型')) {
    //       _showToast('所选文件不是有效的 TFLite 模型');
    //     } else {
    //       _showToast('模型加载失败: ${e.toString().replaceAll('Exception: ', '')}');
    //     }
    //   }
    // }
  }

  // 重置为默认模型
  Future<void> _resetToDefaultModel() async {
    // try {
    //   _showToast('正在重置为默认模型...');
    //   await _modelManager.resetToDefaultModel();
    //
    //   if (mounted) {
    //     setState(() {
    //       _modelInfo = _modelManager.getModelInfo();
    //     });
    //     _showToast('已重置为默认模型！');
    //     Navigator.pop(context); // 关闭对话框
    //   }
    // } catch (e) {
    //   if (mounted) {
    //     _showToast('重置失败: $e');
    //   }
    // }
  }

  // 显示登出确认对话框
  void _showLogoutDialog() {
    showDialog(
      context: context,
      builder: (BuildContext context) {
        return AlertDialog(
          title: const Text('确认退出'),
          content: const Text('您确定要退出登录吗？'),
          actions: [
            TextButton(
              onPressed: () => Navigator.pop(context),
              child: const Text('取消'),
            ),
            TextButton(
              onPressed: () async {
                Navigator.pop(context); // 关闭对话框
                final authService = AuthService();
                await authService.logout();
                if (mounted) {
                  Navigator.pushNamedAndRemoveUntil(
                    context,
                    '/login',
                    (route) => false,
                  );
                }
              },
              child: const Text('确定'),
            ),
          ],
        );
      },
    );
  }

  // 构建菜单项
  Widget _buildMenuItem(IconData icon, String title, VoidCallback onTap) {
    return InkWell(
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.symmetric(vertical: 12),
        child: Row(
          children: [
            Icon(icon, color: Colors.blue[700], size: 22),
            const SizedBox(width: 15),
            Text(
              title,
              style: const TextStyle(fontSize: 16),
            ),
            const Spacer(),
            const Icon(Icons.arrow_forward_ios, size: 16, color: Colors.grey),
          ],
        ),
      ),
    );
  }
}