import 'package:flutter/material.dart';
import 'package:ditredi/ditredi.dart';
import 'package:vector_math/vector_math_64.dart' as vm;
import 'package:vector_math/vector_math_64.dart' show Aabb3;
import '../models/stickman_pose.dart';
import '../models/ble_segment.dart';

class StickmanWidget extends StatefulWidget {
  final List<StickmanPose> poses;
  final bool loop;
  final double width;
  final double height;

  const StickmanWidget({
    super.key,
    required this.poses,
    this.loop = true,
    this.width = 280,
    this.height = 350,
  });

  @override
  State<StickmanWidget> createState() => _StickmanWidgetState();
}

class _StickmanWidgetState extends State<StickmanWidget>
    with SingleTickerProviderStateMixin {
  late AnimationController _controller;
  int _currentFrameIndex = 0;
  bool _isPlaying = true;
  final _ditrediController = DiTreDiController();

  @override
  void initState() {
    super.initState();
    _controller = AnimationController(
      vsync: this,
      duration: Duration(
        milliseconds: widget.poses.length > 1 ? (widget.poses.length - 1) * 20 : 1000,
      ),
    )..addListener(_onFrameUpdate);

    if (widget.loop) {
      _controller.repeat();
    } else {
      _controller.forward();
    }
  }

  @override
  void didUpdateWidget(StickmanWidget oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.poses != widget.poses) {
      _controller.duration = Duration(
        milliseconds: widget.poses.length > 1 ? (widget.poses.length - 1) * 20 : 1000,
      );
      _currentFrameIndex = 0;
      if (_isPlaying) {
        if (widget.loop) {
          _controller.repeat();
        } else {
          _controller.forward(from: 0);
        }
      }
    }
  }

  void _onFrameUpdate() {
    if (widget.poses.isEmpty) return;
    final newIndex = (_controller.value * (widget.poses.length - 1)).round().clamp(0, widget.poses.length - 1);
    if (newIndex != _currentFrameIndex) {
      setState(() => _currentFrameIndex = newIndex);
    }
  }

  void _togglePlayback() {
    setState(() {
      _isPlaying = !_isPlaying;
      if (_isPlaying) {
        _controller.repeat();
      } else {
        _controller.stop();
      }
    });
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  List<Model3D> _buildStickmanScene(StickmanPose pose) {
    final lines = <Model3D>[];

    final headCenter = vm.Vector3(0, 170, 0);
    final neck = vm.Vector3(0, 150, 0);
    final shoulderL = vm.Vector3(-40, 140, 0);
    final shoulderR = vm.Vector3(40, 140, 0);
    final hipCenter = vm.Vector3(0, 80, 0);
    final hipL = vm.Vector3(-20, 80, 0);
    final hipR = vm.Vector3(20, 80, 0);
    final kneeL = vm.Vector3(-20, 45, 0);
    final kneeR = vm.Vector3(20, 45, 0);
    final ankleL = vm.Vector3(-20, 10, 0);
    final ankleR = vm.Vector3(20, 10, 0);

    final bodyColor = const Color(0xFF4A4A4A);
    final accentColor = const Color(0xFF7C4DFF);
    final leftHandColor = const Color(0xFFE91E63);
    final rightHandColor = const Color(0xFF2196F3);

    lines.add(Line3D(headCenter, neck, color: bodyColor, width: 3));
    lines.add(Line3D(neck, shoulderL, color: bodyColor, width: 3));
    lines.add(Line3D(neck, shoulderR, color: bodyColor, width: 3));
    lines.add(Line3D(neck, hipCenter, color: bodyColor, width: 3.5));
    lines.add(Line3D(hipCenter, hipL, color: bodyColor, width: 3));
    lines.add(Line3D(hipCenter, hipR, color: bodyColor, width: 3));
    lines.add(Line3D(hipL, kneeL, color: bodyColor, width: 3));
    lines.add(Line3D(hipR, kneeR, color: bodyColor, width: 3));
    lines.add(Line3D(kneeL, ankleL, color: bodyColor, width: 3));
    lines.add(Line3D(kneeR, ankleR, color: bodyColor, width: 3));

    final elbowL = vm.Vector3(shoulderL.x, shoulderL.y - 35, 0);
    lines.add(Line3D(shoulderL, elbowL, color: bodyColor, width: 3));

    final forearmBaseL = vm.Vector3(0, -30, 0);
    final rotatedForearmL = StickmanPose.rotateVector3(forearmBaseL, pose.leftWristQuat);
    final wristL = elbowL + rotatedForearmL;
    lines.add(Line3D(elbowL, wristL, color: accentColor, width: 4));

    final elbowR = vm.Vector3(shoulderR.x, shoulderR.y - 35, 0);
    lines.add(Line3D(shoulderR, elbowR, color: bodyColor, width: 3));

    final forearmBaseR = vm.Vector3(0, -30, 0);
    final rotatedForearmR = StickmanPose.rotateVector3(forearmBaseR, pose.rightWristQuat);
    final wristR = elbowR + rotatedForearmR;
    lines.add(Line3D(elbowR, wristR, color: accentColor, width: 4));

    lines.add(Point3D(headCenter, color: bodyColor));
    lines.add(Point3D(neck, color: bodyColor));
    lines.add(Point3D(shoulderL, color: bodyColor));
    lines.add(Point3D(shoulderR, color: bodyColor));
    lines.add(Point3D(elbowL, color: bodyColor));
    lines.add(Point3D(elbowR, color: bodyColor));
    lines.add(Point3D(hipCenter, color: bodyColor));
    lines.add(Point3D(wristL, color: leftHandColor));
    lines.add(Point3D(wristR, color: rightHandColor));

    final headR = 15.0;
    lines.add(Line3D(vm.Vector3(headCenter.x - headR, headCenter.y, 0), vm.Vector3(headCenter.x + headR, headCenter.y, 0), color: bodyColor, width: 2.5));
    lines.add(Line3D(vm.Vector3(headCenter.x, headCenter.y - headR, 0), vm.Vector3(headCenter.x, headCenter.y + headR, 0), color: bodyColor, width: 2.5));

    return lines;
  }

  @override
  Widget build(BuildContext context) {
    if (widget.poses.isEmpty) {
      return SizedBox(
        width: widget.width,
        height: widget.height,
        child: const Center(child: Text('无姿态数据', style: TextStyle(color: Colors.grey))),
      );
    }

    final pose = widget.poses[_currentFrameIndex.clamp(0, widget.poses.length - 1)];
    final scene = _buildStickmanScene(pose);

    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        Container(
          width: widget.width,
          height: widget.height,
          decoration: BoxDecoration(
            color: Colors.white,
            border: Border.all(color: Colors.grey.shade300),
            borderRadius: BorderRadius.circular(12),
          ),
          child: DiTreDiDraggable(
            controller: _ditrediController,
            child: DiTreDi(
              figures: scene,
              controller: _ditrediController,
              config: const DiTreDiConfig(
                defaultLineWidth: 2.0,
                defaultPointWidth: 5.0,
                perspective: true,
              ),
              bounds: Aabb3.minMax(
                vm.Vector3(-100, -10, -100),
                vm.Vector3(100, 200, 100),
              ),
            ),
          ),
        ),
        const SizedBox(height: 4),
        Row(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            IconButton(
              onPressed: _togglePlayback,
              icon: Icon(_isPlaying ? Icons.pause : Icons.play_arrow),
              iconSize: 20,
              padding: EdgeInsets.zero,
              constraints: const BoxConstraints(minWidth: 32, minHeight: 32),
            ),
            Text(
              '${_currentFrameIndex + 1}/${widget.poses.length}',
              style: const TextStyle(fontSize: 11, color: Colors.grey),
            ),
            const SizedBox(width: 8),
            const Icon(Icons.threed_rotation, size: 14, color: Colors.grey),
            const Text(' 拖动旋转', style: TextStyle(fontSize: 10, color: Colors.grey)),
          ],
        ),
      ],
    );
  }
}
