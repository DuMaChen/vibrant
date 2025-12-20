import 'package:flutter/material.dart';
import 'package:flutterdemo/sub_widgets/bluetooth_full_page.dart';
import 'package:shared_preferences/shared_preferences.dart';

import 'home_page.dart';
import 'sports_page.dart';
import 'device_page.dart';
import 'profile_page.dart';
import 'my_sports_record_page.dart';
import 'pages/login_page.dart';


void main() {
  runApp(const MyApp());
}

class MyApp extends StatelessWidget {
  const MyApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Project Vibrant Motion',
      theme: ThemeData(
        colorScheme: ColorScheme.fromSeed(seedColor: Colors.pinkAccent),
        useMaterial3: true,
      ),
      initialRoute: '/',
      routes: {
        '/': (context) => const AuthWrapper(),
        '/login': (context) => const LoginPage(),
        '/home': (context) => const MyHomePage(title: 'Vibrant Motion'),
      },
    );
  }
}

class AuthWrapper extends StatefulWidget {
  const AuthWrapper({super.key});

  @override
  State<AuthWrapper> createState() => _AuthWrapperState();
}

class _AuthWrapperState extends State<AuthWrapper> {
  bool _isLoading = true;
  bool _isLoggedIn = false;

  @override
  void initState() {
    super.initState();
    _checkAuthStatus();
  }

  Future<void> _checkAuthStatus() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      final isLoggedIn = prefs.getBool('is_logged_in') ?? false;

      if (!mounted) return;
      setState(() {
        _isLoggedIn = isLoggedIn;
        _isLoading = false;
      });
    } catch (e) {
      if (!mounted) return;
      setState(() {
        _isLoggedIn = false;
        _isLoading = false;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    if (_isLoading) {
      return const Scaffold(
        body: Center(
          child: CircularProgressIndicator(),
        ),
      );
    }

    if (_isLoggedIn) {
      return const MyHomePage(title: 'Vibrant Motion');
    } else {
      return const LoginPage();
    }
  }
}

class MyHomePage extends StatefulWidget {
  const MyHomePage({super.key, required this.title});

  final String title;

  @override
  State<MyHomePage> createState() => _MyHomePageState();
}

class _MyHomePageState extends State<MyHomePage> {
  int _selectedIndex = 0;

  // 页面列表
  final List<Widget> _pages = [
    const HomePage(),
    const SportsPage(),
    const DevicePage(),
    const ProfilePage(),
    const MySportsRecordPage(),
    const BluetoothFullPage(),
  ];

  // 处理底部导航栏点击事件
  void _onItemTapped(int index) {
    setState(() {
      _selectedIndex = index;
    });
  }

  @override
  Widget build(BuildContext context) {
    final screenWidth = MediaQuery
        .of(context)
        .size
        .width;
    final isWideScreen = screenWidth > 800; // Web端判断阈值

    return Scaffold(
      appBar: AppBar(
          flexibleSpace: Container(
            decoration: const BoxDecoration(
              gradient: LinearGradient(
                begin: Alignment.centerLeft,
                end: Alignment.centerRight,
                colors: [
                  Color(0xfffbc2eb), // 粉红色
                  Color(0xFFa6c1ee), // 深紫色
                ],
                stops: [0.0, 1.0],
              ),
            ),
          ),
        title: Text(widget.title),
      ),
      body: Row(
        children: [
          // 主内容区域

          // 左侧边栏 - 仅在宽屏时显示
          if (isWideScreen)
            Container(
              width: 280,
              decoration: BoxDecoration(
                color: Theme
                    .of(context)
                    .colorScheme
                    .surface,
                border: Border(
                  right: BorderSide(
                    color: Theme
                        .of(context)
                        .dividerColor,
                    width: 1,
                  ),
                ),
              ),
              child: _buildSideNavigation(),
            ),
          Expanded(
            child: AnimatedSwitcher(
              duration: const Duration(milliseconds: 300),
              child: _pages[_selectedIndex],
            ),
          ),
        ],
      ),
      // 底部导航栏 - 仅在窄屏时显示
      bottomNavigationBar: isWideScreen ? null : BottomNavigationBar(
        items: const [
          BottomNavigationBarItem(
            icon: Icon(Icons.home),
            label: '首页',
          ),
          BottomNavigationBarItem(
            icon: Icon(Icons.directions_run),
            label: '运动',
          ),
          BottomNavigationBarItem(
            icon: Icon(Icons.devices),
            label: '设备',
          ),
          BottomNavigationBarItem(
            icon: Icon(Icons.person),
            label: '我的',
          ),
        ],
        currentIndex: _selectedIndex,
        selectedItemColor: Colors.blue,
        unselectedItemColor: Colors.grey,
        onTap: _onItemTapped,
        type: BottomNavigationBarType.fixed,
        selectedIconTheme: const IconThemeData(size: 28),
        unselectedIconTheme: const IconThemeData(size: 24),
        selectedLabelStyle: const TextStyle(fontWeight: FontWeight.bold),
      ),
    );
  }

  // 构建侧边导航栏
  Widget _buildSideNavigation() {
    final List<Map<String, Object>> navigationItems = const [
      {'icon': Icons.home, 'label': '首页', 'index': 0},
      {'icon': Icons.directions_run, 'label': '运动', 'index': 1},
      {'icon': Icons.devices, 'label': '设备', 'index': 2},
      {'icon': Icons.person, 'label': '我的', 'index': 3},
    ];

    return Column(
      children: [
        const SizedBox(height: 20),
        const Text(
          '导航菜单',
          style: TextStyle(
            fontSize: 18,
            fontWeight: FontWeight.bold,
          ),
        ),
        const SizedBox(height: 20),
        Expanded(
          child: ListView.builder(
            itemCount: navigationItems.length,
            itemBuilder: (context, index) {
              final item = navigationItems[index];
              final isSelected = _selectedIndex == item['index'];

              return Container(
                margin: const EdgeInsets.symmetric(horizontal: 12, vertical: 4),
                decoration: BoxDecoration(
                  borderRadius: BorderRadius.circular(12),
                  color: isSelected
                      ? Theme
                      .of(context)
                      .colorScheme
                      .primaryContainer
                      : Colors.transparent,
                ),
                child: ListTile(
                  leading: Icon(
                    item['icon'] as IconData,
                    color: isSelected
                        ? Theme
                        .of(context)
                        .colorScheme
                        .primary
                        : Theme
                        .of(context)
                        .colorScheme
                        .onSurface,
                    size: 24,
                  ),
                  title: Text(
                    item['label'] as String,
                    style: TextStyle(
                      color: isSelected
                          ? Theme
                          .of(context)
                          .colorScheme
                          .primary
                          : Theme
                          .of(context)
                          .colorScheme
                          .onSurface,
                      fontWeight: isSelected ? FontWeight.bold : FontWeight
                          .normal,
                    ),
                  ),
                  onTap: () => _onItemTapped(item['index'] as int),
                  shape: RoundedRectangleBorder(
                    borderRadius: BorderRadius.circular(12),
                  ),
                ),
              );
            },
          ),
        ),
      ],
    );
  }
}
