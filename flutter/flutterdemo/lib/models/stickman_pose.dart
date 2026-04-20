import 'dart:ui';
import 'dart:math' as math;
import 'ble_segment.dart';

class StickmanPose {
  final ImuQuaternion leftWristQuat;
  final ImuQuaternion rightWristQuat;
  final Duration timestamp;

  const StickmanPose({
    required this.leftWristQuat,
    required this.rightWristQuat,
    required this.timestamp,
  });

  static Offset rotateVector(Offset baseVector, ImuQuaternion q) {
    final w = q.w, x = q.x, y = q.y, z = q.z;
    final r00 = 1 - 2 * (y * y + z * z);
    final r01 = 2 * (x * y - w * z);
    final r10 = 2 * (x * y + w * z);
    final r11 = 1 - 2 * (x * x + z * z);
    return Offset(
      r00 * baseVector.dx + r01 * baseVector.dy,
      r10 * baseVector.dx + r11 * baseVector.dy,
    );
  }

  static StickmanPose lerp(StickmanPose a, StickmanPose b, double t) {
    return StickmanPose(
      leftWristQuat: slerp(a.leftWristQuat, b.leftWristQuat, t),
      rightWristQuat: slerp(a.rightWristQuat, b.rightWristQuat, t),
      timestamp: Duration(
        milliseconds: (a.timestamp.inMilliseconds +
                (b.timestamp.inMilliseconds - a.timestamp.inMilliseconds) * t)
            .round(),
      ),
    );
  }

  static ImuQuaternion slerp(ImuQuaternion a, ImuQuaternion b, double t) {
    double dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;

    double bw = b.w, bx = b.x, by = b.y, bz = b.z;
    if (dot < 0) {
      dot = -dot;
      bw = -bw;
      bx = -bx;
      by = -by;
      bz = -bz;
    }

    if (dot > 0.9995) {
      return ImuQuaternion(
        a.w + t * (bw - a.w),
        a.x + t * (bx - a.x),
        a.y + t * (by - a.y),
        a.z + t * (bz - a.z),
      ).normalize();
    }

    final theta0 = math.acos(dot.clamp(-1.0, 1.0));
    final theta = theta0 * t;
    final sinTheta = math.sin(theta);
    final sinTheta0 = math.sin(theta0);
    final s0 = math.cos(theta) - dot * sinTheta / sinTheta0;
    final s1 = sinTheta / sinTheta0;

    return ImuQuaternion(
      s0 * a.w + s1 * bw,
      s0 * a.x + s1 * bx,
      s0 * a.y + s1 * by,
      s0 * a.z + s1 * bz,
    ).normalize();
  }
}
