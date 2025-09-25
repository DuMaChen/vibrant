import 'package:flutter/material.dart';
import 'bluetooth_widget.dart';

class BluetoothFullPage extends StatelessWidget {
  const BluetoothFullPage({super.key});

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('蓝牙连接'),
        backgroundColor: Colors.greenAccent,
        elevation: 1,
      ),
      body: const BluetoothWidget(),
    );
  }
}