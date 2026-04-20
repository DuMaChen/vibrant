import 'package:flutter/material.dart';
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
    this.width = 200,
    this.height = 280,
  });

  @override
  State<StickmanWidget> createState() => _StickmanWidgetState();
}

class _StickmanWidgetState extends State<StickmanWidget>
    with SingleTickerProviderStateMixin {
  late AnimationController _controller;
  int _currentFrameIndex = 0;
  bool _isPlaying = true;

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
          child: CustomPaint(
            painter: StickmanPainter(pose: pose),
            size: Size(widget.width, widget.height),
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
          ],
        ),
      ],
    );
  }
}

class StickmanPainter extends CustomPainter {
  final StickmanPose pose;

  static const double headCenterX = 0.5;
  static const double headCenterY = 0.10;
  static const double headRadius = 0.055;
  static const double neckX = 0.5;
  static const double neckY = 0.155;
  static const double shoulderLeftX = 0.35;
  static const double shoulderLeftY = 0.20;
  static const double shoulderRightX = 0.65;
  static const double shoulderRightY = 0.20;
  static const double hipCenterX = 0.5;
  static const double hipCenterY = 0.55;
  static const double hipLeftX = 0.42;
  static const double hipLeftY = 0.55;
  static const double hipRightX = 0.58;
  static const double hipRightY = 0.55;
  static const double footLeftX = 0.38;
  static const double footLeftY = 0.88;
  static const double footRightX = 0.62;
  static const double footRightY = 0.88;
  static const double upperArmLen = 0.13;
  static const double forearmLen = 0.11;

  StickmanPainter({required this.pose});

  @override
  void paint(Canvas canvas, Size size) {
    final bodyPaint = Paint()
      ..color = const Color(0xFF4A4A4A)
      ..strokeWidth = 3.5
      ..strokeCap = StrokeCap.round
      ..style = PaintingStyle.stroke;

    final jointPaint = Paint()
      ..color = const Color(0xFF6A6A6A)
      ..style = PaintingStyle.fill;

    final headPaint = Paint()
      ..color = const Color(0xFF4A4A4A)
      ..style = PaintingStyle.stroke
      ..strokeWidth = 3.0;

    final accentPaint = Paint()
      ..color = const Color(0xFF7C4DFF)
      ..strokeWidth = 4.0
      ..strokeCap = StrokeCap.round
      ..style = PaintingStyle.stroke;

    final s = size;

    _drawLine(canvas, bodyPaint, s, neckX, neckY, hipCenterX, hipCenterY);

    _drawLine(canvas, bodyPaint, s, neckX, neckY, shoulderLeftX, shoulderLeftY);
    _drawLine(canvas, bodyPaint, s, neckX, neckY, shoulderRightX, shoulderRightY);

    _drawLine(canvas, bodyPaint, s, hipLeftX, hipLeftY, footLeftX, footLeftY);
    _drawLine(canvas, bodyPaint, s, hipRightX, hipRightY, footRightX, footRightY);

    _drawLine(canvas, bodyPaint, s, hipCenterX, hipCenterY, hipLeftX, hipLeftY);
    _drawLine(canvas, bodyPaint, s, hipCenterX, hipCenterY, hipRightX, hipRightY);

    _drawArm(canvas, bodyPaint, accentPaint, jointPaint, s,
        shoulderLeftX, shoulderLeftY, pose.leftWristQuat, true);
    _drawArm(canvas, bodyPaint, accentPaint, jointPaint, s,
        shoulderRightX, shoulderRightY, pose.rightWristQuat, false);

    canvas.drawCircle(
      Offset(headCenterX * s.width, headCenterY * s.height),
      headRadius * s.height,
      headPaint,
    );

    _drawJoint(canvas, jointPaint, s, neckX, neckY, 3);
    _drawJoint(canvas, jointPaint, s, hipCenterX, hipCenterY, 3);
    _drawJoint(canvas, jointPaint, s, shoulderLeftX, shoulderLeftY, 3);
    _drawJoint(canvas, jointPaint, s, shoulderRightX, shoulderRightY, 3);
  }

  void _drawArm(Canvas canvas, Paint armPaint, Paint accentPaint, Paint jointPaint,
      Size s, double shoulderX, double shoulderY, ImuQuaternion wristQuat, bool isLeft) {
    final elbowX = shoulderX;
    final elbowY = shoulderY + upperArmLen;

    _drawLine(canvas, armPaint, s, shoulderX, shoulderY, elbowX, elbowY);

    final forearmBase = Offset(0, forearmLen);
    final rotatedForearm = StickmanPose.rotateVector(forearmBase, wristQuat);
    final wristX = elbowX + rotatedForearm.dx;
    final wristY = elbowY + rotatedForearm.dy;

    _drawLine(canvas, accentPaint, s, elbowX, elbowY, wristX, wristY);

    _drawJoint(canvas, jointPaint, s, elbowX, elbowY, 3);

    final handPaint = Paint()
      ..color = isLeft ? const Color(0xFFE91E63) : const Color(0xFF2196F3)
      ..style = PaintingStyle.fill;
    canvas.drawCircle(
      Offset(wristX * s.width, wristY * s.height),
      4,
      handPaint,
    );
  }

  void _drawLine(Canvas canvas, Paint paint, Size s,
      double x1, double y1, double x2, double y2) {
    canvas.drawLine(
      Offset(x1 * s.width, y1 * s.height),
      Offset(x2 * s.width, y2 * s.height),
      paint,
    );
  }

  void _drawJoint(Canvas canvas, Paint paint, Size s, double x, double y, double radius) {
    canvas.drawCircle(Offset(x * s.width, y * s.height), radius, paint);
  }

  @override
  bool shouldRepaint(StickmanPainter oldDelegate) {
    return oldDelegate.pose != pose;
  }
}
