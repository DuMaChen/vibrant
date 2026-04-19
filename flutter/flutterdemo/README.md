# Vibrant Motion

跨平台运动追踪应用，支持 Android、iOS、Web 和 Windows 平台。

## 功能特性

- 运动数据追踪与分析
- 蓝牙设备连接 (MPU9250传感器)
- AI运动识别
- 多平台支持

## 项目结构

```
flutterdemo/
├── lib/                    # Flutter 前端源码
│   ├── main.dart          # 应用入口
│   ├── home_page.dart     # 首页
│   ├── sports_page.dart   # 运动页面
│   ├── device_page.dart   # 设备页面
│   ├── profile_page.dart  # 个人中心
│   ├── my_sports_record_page.dart  # 运动记录
│   ├── models/            # 数据模型
│   ├── pages/             # 子页面
│   ├── services/          # 业务服务
│   └── widgets/           # 可复用组件
├── node_backend/          # Node.js 后端服务
├── docs/                  # 文档
└── test/                  # 测试文件
```

## 快速开始

### 环境要求

- Flutter SDK ^3.9.0
- Dart SDK ^3.9.0
- Node.js 18+
- PostgreSQL 14+ (后端数据库)

### 安装依赖

```bash
# Flutter 前端
flutter pub get

# Node.js 后端
cd node_backend && npm install
```

### 运行应用

```bash
# 开发模式
flutter run

# 指定平台
flutter run -d android
flutter run -d chrome
flutter run -d windows
```

### 构建应用

```bash
flutter build apk      # Android
flutter build ios      # iOS
flutter build web      # Web
flutter build windows  # Windows
```

## 文档导航

| 文档 | 说明 |
|------|------|
| [AGENTS.md](./AGENTS.md) | 项目上下文指南 |
| [后端技术规格](./node_backend/backend_tech_spec.md) | Node.js后端技术规范 |

## 主要功能模块

### 1. 用户认证
- 登录/注册
- JWT Token 认证
- 自动登录状态检查

### 2. 运动追踪
- 运动数据展示
- 运动详情页面
- 运动记录历史
- 收藏功能

### 3. 蓝牙设备连接
- flutter_blue_plus 蓝牙连接
- MPU9250 传感器数据读取
- 实时数据传输

### 4. AI 功能
- AI 聊天助手
- TensorFlow Lite 运动识别
- 5种活动分类识别

### 5. 传感器数据管理
- 上传传感器数据文件
- 下载传感器数据记录
- 支持多种文件格式 (JSON, CSV)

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
- `GET /records` - 获取传感器数据记录
- `POST /records/upload` - 上传传感器数据
- `GET /analysis/summary` - 获取运动分析汇总

## 技术栈

### 前端
- Flutter / Dart
- fl_chart (图表)
- flutter_blue_plus (蓝牙)
- tflite_flutter (AI推理)

### 后端
- Node.js / Express
- PostgreSQL
- JWT 认证
- Multer (文件上传)

## 开发规范

- 遵循 `flutter_lints` 推荐规则
- Material Design 3 组件
- 颜色主题：粉色到紫色渐变

## 版本

- 当前版本: 0.1.2+1
- Dart SDK: ^3.9.0

## 许可证

私有项目，禁止公开发布。