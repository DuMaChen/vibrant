import 'dart:typed_data';



/// 控制信号数据结构（32字节）
/// 基于文档 ctrl_signal.h 中的定义
// class CtrlSignal {
//   // 上位机ID (0-255)
//   // 注: 上位机ID中0xfe唯一确定发送者为主控
//   int mainId;
//
//   // 目标ID (0-255)
//   int targetId;
//
//   // 版本号(高8位)+信号类型(低8位)（2字节）
//   // 版本号: 主控版本号，本机的主控版本号见之前定义
//   int versionType;
//
//   // 序列号 (0-4294967295)
//   int sequenceNum;
//
//   // 时间戳 (单位: 微秒)
//   int timestamp;
//
//   // 控制信号:
//   // 0x01: Sync时间戳同步
//   // 0x02: Calibrate校准ICM陀螺仪
//   // 0x04: Start开始录制
//   // 0x08: Resume恢复录制
//   // 0x10: Pause暂停录制
//   // 0x20: Stop停止录制
//   // 0x40: Reset复位
//   // 0x80: Emergency紧急停止
//   int controlSignal;
//
//   // 通信标志，仿照TCP:
//   // 0x01: SYN同步
//   // 0x02: ACK确认
//   // 0x04: URG紧急数据
//   // 0x08: RST重置连接
//   // 0x10: FIN结束连接
//   // 0x20: PSH推送
//   // 0x40: TIMEOUT超时
//   // 0x80: Reserved保留
//   int commFlag;
//
//   // 校验和: 前31字节累加和低8位
//   int checksum;
//
//   // 首部长度（固定为4字节，兼容扩展）
//   int hdrLen;
//
//   // 预留字段，填充0
//   List<int> reserved;
//
//   CtrlSignal({
//     required this.mainId,
//     required this.targetId,
//     required this.versionType,
//     required this.sequenceNum,
//     required this.timestamp,
//     required this.controlSignal,
//     required this.commFlag,
//     this.checksum = 0,
//     this.hdrLen = 0,
//     List<int>? reserved,
//   }) : reserved = reserved ?? List.filled(CtrlSignalConstants.reservedSize, 0);
//
//
//
//   /// 计算校验和
//   /// 参考文档 ctrl_signal.c 中的 calc_checksum 函数
//   int calculateChecksum() {
//     int sum = 0;
//
//     // 按照结构体字节顺序累加，跳过checksum字段本身
//     sum += mainId;
//     sum += targetId;
//     sum += (versionType >> 8) & 0xFF; // 高字节
//     sum += versionType & 0xFF;        // 低字节
//
//     // sequenceNum (4字节)
//     sum += (sequenceNum >> 24) & 0xFF;
//     sum += (sequenceNum >> 16) & 0xFF;
//     sum += (sequenceNum >> 8) & 0xFF;
//     sum += sequenceNum & 0xFF;
//
//     // timestamp (4字节)
//     sum += (timestamp >> 24) & 0xFF;
//     sum += (timestamp >> 16) & 0xFF;
//     sum += (timestamp >> 8) & 0xFF;
//     sum += timestamp & 0xFF;
//
//     sum += controlSignal;
//     sum += commFlag;
//     // 跳过checksum字段
//     sum += hdrLen;
//
//     // 预留字段
//     for (int i = 0; i < reserved.length; i++) {
//       sum += reserved[i];
//     }
//
//     return sum & 0xFF; // 取低8位
//   }
//
//   /// 转换为字节数组用于蓝牙传输
//   Uint8List toBytes() {
//     // 计算并设置首部长度
//     hdrLen = 32 - CtrlSignalConstants.reservedSize;
//
//     // 计算校验和
//     checksum = calculateChecksum();
//
//     ByteData byteData = ByteData(32);
//     int offset = 0;
//
//     byteData.setUint8(offset++, mainId);
//     byteData.setUint8(offset++, targetId);
//     byteData.setUint16(offset, versionType, Endian.little);
//     offset += 2;
//     byteData.setUint32(offset, sequenceNum, Endian.little);
//     offset += 4;
//     byteData.setUint32(offset, timestamp, Endian.little);
//     offset += 4;
//     byteData.setUint8(offset++, controlSignal);
//     byteData.setUint8(offset++, commFlag);
//     byteData.setUint8(offset++, checksum);
//     byteData.setUint8(offset++, hdrLen);
//
//     // 填充预留字段
//     for (int i = 0; i < reserved.length; i++) {
//       byteData.setUint8(offset++, reserved[i]);
//     }
//
//     return byteData.buffer.asUint8List();
//   }
//
//   /// 从字节数组解析控制信号
//   static CtrlSignal? fromBytes(Uint8List bytes) {
//     if (bytes.length != 32) {
//       return null;
//     }
//
//     ByteData byteData = ByteData.sublistView(bytes);
//     int offset = 0;
//
//     int mainId = byteData.getUint8(offset++);
//     int targetId = byteData.getUint8(offset++);
//     int versionType = byteData.getUint16(offset, Endian.little);
//     offset += 2;
//     int sequenceNum = byteData.getUint32(offset, Endian.little);
//     offset += 4;
//     int timestamp = byteData.getUint32(offset, Endian.little);
//     offset += 4;
//     int controlSignal = byteData.getUint8(offset++);
//     int commFlag = byteData.getUint8(offset++);
//     int checksum = byteData.getUint8(offset++);
//     int hdrLen = byteData.getUint8(offset++);
//
//     List<int> reserved = [];
//     for (int i = 0; i < CtrlSignalConstants.reservedSize; i++) {
//       reserved.add(byteData.getUint8(offset++));
//     }
//
//     CtrlSignal signal = CtrlSignal(
//       mainId: mainId,
//       targetId: targetId,
//       versionType: versionType,
//       sequenceNum: sequenceNum,
//       timestamp: timestamp,
//       controlSignal: controlSignal,
//       commFlag: commFlag,
//       checksum: checksum,
//       hdrLen: hdrLen,
//       reserved: reserved,
//     );
//
//     // 验证校验和
//     if (signal.calculateChecksum() != checksum) {
//       print('校验和验证失败: 计算值=${signal.calculateChecksum()}, 接收值=$checksum');
//       return null;
//     }
//
//     return signal;
//   }
//
//   @override
//   String toString() {
//     return 'CtrlSignal{mainId: 0x${mainId.toRadixString(16).padLeft(2, '0')}, '
//            'targetId: 0x${targetId.toRadixString(16).padLeft(2, '0')}, '
//            'versionType: 0x${versionType.toRadixString(16).padLeft(4, '0')}, '
//            'sequenceNum: $sequenceNum, '
//            'timestamp: $timestamp, '
//            'controlSignal: 0x${controlSignal.toRadixString(16).padLeft(2, '0')}, '
//            'commFlag: 0x${commFlag.toRadixString(16).padLeft(2, '0')}, '
//            'checksum: 0x${checksum.toRadixString(16).padLeft(2, '0')}}';
//   }
//
//   /// 创建启动设备控制信号
//   /// 发送指令码：0x40 (CTRL_SIGNAL_RESET)
//   static CtrlSignal createStartDeviceSignal(int sequenceNum) {
//     return CtrlSignal(
//       mainId: CtrlSignalConstants.mainControlId,
//       targetId: CtrlSignalConstants.sensorId,
//       versionType: CtrlSignalConstants.versionType,
//       sequenceNum: sequenceNum,
//       timestamp: DateTime.now().microsecondsSinceEpoch,
//       controlSignal: CtrlSignalConstants.ctrlSignalReset,
//       commFlag: CtrlSignalConstants.commFlagSyn,
//     );
//   }
//
//   /// 创建开始录制控制信号
//   /// 发送指令码：0x04(CTRL_SIGNAL_START)
//   static CtrlSignal createStartRecordingSignal(int sequenceNum) {
//     return CtrlSignal(
//       mainId: CtrlSignalConstants.mainControlId,
//       targetId: CtrlSignalConstants.sensorId,
//       versionType: CtrlSignalConstants.versionType,
//       sequenceNum: sequenceNum,
//       timestamp: DateTime.now().microsecondsSinceEpoch,
//       controlSignal: CtrlSignalConstants.ctrlSignalStart,
//       commFlag: CtrlSignalConstants.commFlagPsh,
//     );
//   }
//
//   /// 创建停止录制控制信号
//   /// 发送指令码：0x20 (CTRL_SIGNAL_STOP)
//   static CtrlSignal createStopRecordingSignal(int sequenceNum) {
//     return CtrlSignal(
//       mainId: CtrlSignalConstants.mainControlId,
//       targetId: CtrlSignalConstants.sensorId,
//       versionType: CtrlSignalConstants.versionType,
//       sequenceNum: sequenceNum,
//       timestamp: DateTime.now().microsecondsSinceEpoch,
//       controlSignal: CtrlSignalConstants.ctrlSignalStop,
//       commFlag: CtrlSignalConstants.commFlagPsh,
//     );
//   }
//
//   /// 创建暂停录制控制信号
//   /// 发送指令码：0x10 (CTRL_SIGNAL_PAUSE)
//   static CtrlSignal createPauseRecordingSignal(int sequenceNum) {
//     return CtrlSignal(
//       mainId: CtrlSignalConstants.mainControlId,
//       targetId: CtrlSignalConstants.sensorId,
//       versionType: CtrlSignalConstants.versionType,
//       sequenceNum: sequenceNum,
//       timestamp: DateTime.now().microsecondsSinceEpoch,
//       controlSignal: CtrlSignalConstants.ctrlSignalPause,
//       commFlag: CtrlSignalConstants.commFlagPsh,
//     );
//   }
//
//   /// 创建恢复录制控制信号
//   /// 发送指令码：0x08 (CTRL_SIGNAL_RESUME)
//   static CtrlSignal createResumeRecordingSignal(int sequenceNum) {
//     return CtrlSignal(
//       mainId: CtrlSignalConstants.mainControlId,
//       targetId: CtrlSignalConstants.sensorId,
//       versionType: CtrlSignalConstants.versionType,
//       sequenceNum: sequenceNum,
//       timestamp: DateTime.now().microsecondsSinceEpoch,
//       controlSignal: CtrlSignalConstants.ctrlSignalResume,
//       commFlag: CtrlSignalConstants.commFlagPsh,
//     );
//   }
//
//   /// 创建停止设备控制信号（紧急停止）
//   /// 发送指令码：0x80 (CTRL_SIGNAL_EMERGENCY_STOP)
//   static CtrlSignal createStopDeviceSignal(int sequenceNum) {
//     return CtrlSignal(
//       mainId: CtrlSignalConstants.mainControlId,
//       targetId: CtrlSignalConstants.sensorId,
//       versionType: CtrlSignalConstants.versionType,
//       sequenceNum: sequenceNum,
//       timestamp: DateTime.now().microsecondsSinceEpoch,
//       controlSignal: CtrlSignalConstants.ctrlSignalEmergencyStop,
//       commFlag: CtrlSignalConstants.commFlagRst,
//     );
//   }
// }

/// 控制信号常量定义
/// 基于文档 ctrl_signal.h 中的定义
class CtrlSignalConstants {
  // 控制信号长度
  static const int ctrlSignalLen = 32;
  
  // 版本号: 主控版本号为1.0.0，低8位为信号类型
  static const int versionType = 0x0100;
  
  // 广播地址
  static const int targetBroadcast = 0xff;
  
  // 通信标志
  static const int commFlagSyn = 0x01;     // 同步
  static const int commFlagAck = 0x02;     // 确认
  static const int commFlagUrg = 0x04;     // 紧急数据
  static const int commFlagRst = 0x08;     // 重置连接
  static const int commFlagFin = 0x10;     // 结束连接
  static const int commFlagPsh = 0x20;     // 推送
  static const int commFlagTimeout = 0x40; // 超时
  static const int commFlagReserved = 0x80; // 保留
  
  // 控制信号 - 基于最新文档 ctrl_signal.h 中的定义
  static const int ctrlSignalSync = 0x01;      // 时间戳同步
  static const int ctrlSignalCalibrate = 0x02; // 校准ICM陀螺仪（仅在PAUSE、STOP状态下有效）
  static const int ctrlSignalStart = 0x04;     // 开始录制
  static const int ctrlSignalResume = 0x08;    // 恢复录制
  static const int ctrlSignalPause = 0x10;     // 暂停录制
  static const int ctrlSignalStop = 0x20;      // 停止录制
  static const int ctrlSignalReset = 0x40;     // 复位
  static const int ctrlSignalEmergencyStop = 0x80; // 紧急停止
  
  // 兼容性别名 - 保持向后兼容
  static const int ctrlSignalEmergency = ctrlSignalEmergencyStop; // 紧急停止（别名）
  
  // 预留字段大小
  static const int reservedSize = 16;
  
  // 发送方ID（上位机）
  static const int mainControlId = 0xff;
  
  // 接收方ID（主控设备）
  static const int sensorId = 0xfe;

  // 定义数据标志位常量（与C宏定义对应）
  static const int icmRawDataValid = 0xF1;         // 原始数据有效 (二进制: 11110001)
  static const int icmYawpitchrowValid = 0xF2;     // 角度数据有效 (二进制: 11110010)
  static const int icmTimeValid = 0xF4;             // 时间戳有效 (二进制: 11110100)
  static const int icmDataReserved = 0xF8;          // 保留标志 (二进制: 11111000)

// 高4位掩码 (二进制: 11110000)
  static const int highNibbleMask = 0xF0;
// 低4位掩码 (二进制: 00001111)
  static const int lowNibbleMask = 0x0F;

  // 没有数据时，BLESegment的默认长度：22字节（0x12)
  static const int bleSegmentDefaultLength = 0x12;
}