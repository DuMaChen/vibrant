# Vibrant Motion - 项目上下文指南

## 项目概述

**Vibrant Motion** 是一个跨平台运动追踪应用，支持 Android、iOS、Web 和 Windows 平台。该项目包含 Flutter 前端应用和 Node.js 后端服务。

- **版本**: 0.1.2+1
- **Dart SDK**: ^3.9.0
- **主题**: Material Design 3 (粉色/紫色渐变主题)

## 项目结构

```
flutterdemo/
├── lib/                    # Flutter 前端源码
│   ├── main.dart          # 应用入口，导航和认证逻辑
│   ├── home_page.dart     # 首页
│   ├── sports_page.dart   # 运动页面
│   ├── device_page.dart   # 设备页面
│   ├── profile_page.dart  # 个人中心
│   ├── my_sports_record_page.dart  # 运动记录
│   ├── models/            # 数据模型
│   │   ├── sport_model.dart
│   │   ├── mpu9250_data.dart
│   │   └── ctrl_signal.dart
│   ├── pages/             # 子页面
│   │   ├── login_page.dart
│   │   ├── sport_detail_page.dart
│   │   ├── history_page.dart
│   │   ├── favorites_page.dart
│   │   └── about_page.dart
│   ├── services/          # 业务服务
│   │   ├── api_service.dart       # HTTP API 客户端
│   │   ├── auth_service.dart      # 认证服务
│   │   ├── sports_data_service.dart # 运动数据服务
│   │   ├── user_data_service.dart # 用户数据服务
│   │   ├── model_manager.dart     # TensorFlow Lite 模型管理
│   │   ├── storage_service.dart   # 本地存储
│   │   ├── ai_chat_service.dart   # AI 聊天服务
│   │   ├── http_link_service.dart # HTTP 连接服务
│   │   ├── http_link_service_android.dart # Android HTTP 连接服务
│   │   ├── backend/               # 后端接口封装 (待开发)
│   │   └── interfaces/            # 接口定义 (待开发)
│   ├── widgets/           # 可复用组件
│   │   ├── ai_chat_dialog.dart
│   │   └── ai_chat_fab.dart
│   └── sub_widgets/       # 子组件
│       ├── bluetooth_widget.dart
│       └── bluetooth_full_page.dart
├── node_backend/          # Node.js 后端服务
│   ├── index.js          # 服务入口
│   ├── package.json      # Node 依赖
│   └── src/
│       ├── config/       # 配置（数据库连接）
│       │   └── db.js
│       ├── routes/       # API 路由
│       │   ├── authRoutes.js
│       │   ├── sportRoutes.js
│       │   └── userRoutes.js
│       ├── controllers/  # 控制器
│       │   ├── authController.js
│       │   ├── sportController.js
│       │   ├── userController.js
│       │   └── recordController.js
│       ├── models/       # 数据模型
│       │   ├── init.sql
│       │   └── update_sensor_table.sql
│       └── middleware/   # 中间件
│           ├── authMiddleware.js
│           └── uploadMiddleware.js
├── assets/               # 资源文件
│   ├── data/            # JSON 数据
│   │   ├── sports_data.json
│   │   └── user_data.json
│   ├── images/          # 图片资源
│   │   ├── splash.png
│   │   ├── Vibrant Motion Logo.png
│   │   ├── Vibrant Motion.png
│   │   └── vibrant_motion_logo.png
│   └── models/          # TensorFlow Lite 模型
│       ├── activity_model.tflite
│       ├── lightweight_activity_model.tflite
│       ├── stepping_model.tflite
│       ├── scaler_info.json
│       ├── label_map.txt
│       └── final_tfjs_model/
├── android/              # Android 平台配置
├── ios/                  # iOS 平台配置
├── web/                  # Web 平台配置
└── windows/              # Windows 平台配置
```

## 主要功能模块

### 1. 用户认证
- 登录/注册功能
- JWT Token 认证
- SharedPreferences 本地状态持久化
- 自动登录状态检查

### 2. 运动追踪
- 运动数据展示（分类、推荐）
- 运动详情页面
- 运动记录历史
- 收藏功能

### 3. 蓝牙设备连接
- 使用 flutter_blue_plus 连接蓝牙设备
- MPU9250 传感器数据读取
- 实时数据传输

### 4. AI 功能
- AI 聊天助手
- TensorFlow Lite 运动识别模型
- 支持 5 种活动分类：下楼梯、坐着、踏步、上楼梯、行走

### 5. 数据可视化
- 使用 fl_chart 绘制图表
- 运动统计数据展示

### 6. 传感器数据管理
- 上传传感器数据文件
- 下载传感器数据记录
- 删除传感器数据记录
- 支持多种文件格式 (JSON, CSV 等)

## 构建和运行命令

### Flutter 前端

```bash
# 获取依赖
flutter pub get

# 运行应用（开发模式）
flutter run

# 构建 APK（Android）
flutter build apk

# 构建 iOS
flutter build ios

# 构建 Web
flutter build web

# 构建 Windows
flutter build windows

# 代码分析
flutter analyze

# 运行测试
flutter test

# 生成 Drift 数据库代码
flutter pub run build_runner build
```

### Node.js 后端

```bash
cd node_backend

# 安装依赖
npm install

# 开发模式运行（带热重载）
npm run dev

# 生产模式运行
npm start
```

**后端环境变量 (.env)**:
```
PORT=3000
DB_USER=admin
DB_PASSWORD=password
DB_HOST=localhost
DB_PORT=5432
DB_NAME=sports_db
JWT_SECRET=your_super_secret_jwt_key_change_in_production
```

## API 端点

### 认证 API (`/api/auth`)
- `POST /register` - 用户注册
- `POST /login` - 用户登录

### 运动 API (`/api/sports`)
- `GET /` - 获取运动列表
- `GET /:id` - 获取运动详情
- `GET /categories/all` - 获取运动分类

### 用户 API (`/api/user`)
- `GET /profile` - 获取用户信息
- `PUT /profile` - 更新用户信息
- `POST /favorites` - 添加收藏
- `DELETE /favorites/:sportId` - 移除收藏
- `GET /history` - 获取运动历史
- `POST /history` - 添加运动历史

### 传感器数据 API (`/api/user/records`)
- `POST /upload` - 上传传感器数据文件
- `GET /` - 获取传感器数据记录列表
- `GET /:id/download` - 下载传感器数据文件
- `DELETE /:id` - 删除传感器数据记录

## 技术栈详情

### 前端依赖
| 包名 | 版本 | 用途 |
|------|------|------|
| flutter_blue_plus | ^1.32.12 | 蓝牙连接 |
| fl_chart | ^0.66.0 | 图表绘制 |
| tflite_flutter | ^0.10.1 | TensorFlow Lite 推理 |
| http | ^1.1.0 | HTTP 请求 |
| dio | ^5.4.3 | HTTP 客户端 |
| shared_preferences | ^2.2.2 | 本地存储 |
| flutter_secure_storage | ^10.0.0 | 安全存储 |
| drift | ^2.30.1 | 本地数据库 (SQLite) |
| sqlite3_flutter_libs | ^0.5.41 | SQLite 库 |
| permission_handler | ^11.3.1 | 权限管理 |
| image_picker | ^1.0.4 | 图片选择 |
| file_picker | ^8.1.6 | 文件选择 |
| share_plus | ^7.2.2 | 分享功能 |
| intl | ^0.18.1 | 国际化 |
| crypto | ^3.0.3 | 密码哈希处理 |
| json_annotation | ^4.8.1 | JSON 序列化 |

### 后端依赖
| 包名 | 版本 | 用途 |
|------|------|------|
| express | ^4.21.2 | Web 框架 |
| pg | ^8.13.1 | PostgreSQL 客户端 |
| bcryptjs | ^2.4.3 | 密码加密 |
| jsonwebtoken | ^9.0.2 | JWT 认证 |
| cors | ^2.8.5 | 跨域支持 |
| multer | ^2.0.2 | 文件上传 |
| dotenv | ^16.4.7 | 环境变量 |
| morgan | ^1.10.0 | 日志记录 |

## 数据库结构

### 主要数据表

| 表名 | 说明 |
|------|------|
| users | 用户信息表 |
| categories | 运动分类表 |
| sports | 运动项目表 |
| sport_categories | 运动与分类关联表 |
| user_favorites | 用户收藏表 |
| workout_history | 运动历史记录表 |
| sensor_records | 传感器数据文件记录表 |

## 开发规范

### 代码风格
- 遵循 `flutter_lints` 推荐规则
- 使用 Material Design 3 组件
- 颜色主题：粉色到紫色渐变 (`Color(0xfffbc2eb)` → `Color(0xFFa6c1ee)`)

### 目录约定
- `models/`: 数据模型类
- `services/`: 业务逻辑和 API 调用
- `pages/`: 完整页面
- `widgets/`: 可复用组件
- `sub_widgets/`: 功能子组件

### 响应式设计
- 宽屏 (>800px): 左侧边栏导航
- 窄屏: 底部导航栏

### API 服务约定
- 基础 URL: `http://192.168.10.7:3000/api` (可配置，默认值)
- 支持动态配置服务器 IP
- 所有请求携带 JWT Token (Authorization: Bearer)
- 统一错误处理机制
- 连接超时: 5 秒

## 模型文件说明

### TensorFlow Lite 模型
- `activity_model.tflite`: 活动识别模型
- `lightweight_activity_model.tflite`: 轻量级版本
- `stepping_model.tflite`: 踏步识别模型
- 输入特征: 6 个 (陀螺仪 gx, gy, gz + 加速度 ax, ay, az)
- 输出类别: 5 种活动类型

### 配置文件
- `scaler_info.json`: 数据标准化参数 (mean, std)
- `label_map.txt`: 类别索引映射

### 类别映射 (label_map.txt)
```
0: downstairs (下楼梯)
1: sitting (坐着)
2: stepping (踏步)
3: upstairs (上楼梯)
4: walking (行走)
```

## 注意事项

1. **蓝牙功能**: 仅在移动端 (Android/iOS) 可用
2. **模拟器 IP**: 雷电模拟器需使用宿主机局域网 IP 访问后端
3. **模型加载**: Android 平台使用兼容模式，可能返回模拟预测结果
4. **数据库**: 后端启动时自动初始化表结构
5. **Windows 平台**: 需要 Visual Studio 构建工具
6. **文件上传**: 传感器数据文件存储在 `node_backend/uploads/` 目录
7. **服务器 IP 配置**: 可通过 `ApiService.setServerIp()` 动态修改

## 启动流程

1. **后端启动**: 
   - 加载环境变量
   - 连接 PostgreSQL 数据库
   - 初始化数据库表结构 (init.sql, update_sensor_table.sql)
   - 启动 Express 服务器

2. **前端启动**:
   - 检查登录状态 (SharedPreferences)
   - 已登录 → 进入主页
   - 未登录 → 显示登录页面