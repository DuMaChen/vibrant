import 'package:flutter/material.dart';
import 'package:flutterdemo/sub_widgets/bluetooth_full_page.dart';

import 'home_page.dart';
import 'sports_page.dart';
import 'device_page.dart';
import 'profile_page.dart';
import 'my_sports_record_page.dart';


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
      home: const MyHomePage(title: 'Ciallo～(∠・ω )⌒★'),
    );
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
    return Scaffold(
      appBar: AppBar(
        backgroundColor: Theme.of(context).colorScheme.inversePrimary,
        title: Text(widget.title),
      ),
      body: AnimatedSwitcher(
        duration: const Duration(milliseconds: 300),
        child: _pages[_selectedIndex],
      ),
      bottomNavigationBar: BottomNavigationBar(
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
        // 固定显示标签
        type: BottomNavigationBarType.fixed,
        // 选中时放大效果
        selectedIconTheme: const IconThemeData(size: 28),
        unselectedIconTheme: const IconThemeData(size: 24),
        // 选中项文字样式
        selectedLabelStyle: const TextStyle(fontWeight: FontWeight.bold),
        // 确保在不同屏幕尺寸下显示正常
        elevation: 8,
      ),
    );
  }
}
