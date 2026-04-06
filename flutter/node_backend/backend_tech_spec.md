# Vibrant Motion 后端技术架构文档

## 0. 技术栈 (Technology Stack)

本项目采用前后端分离架构，具体技术选型如下：

### 0.1 后端技术栈 (Backend)
*   **运行环境**: Node.js (v18+)
*   **Web 框架**: Express.js (v4.x) - 轻量级、灵活的 Web 应用框架
*   **数据库**: PostgreSQL (v15+) - 强大的开源关系型数据库
*   **容器化**: Docker - 用于快速部署和隔离数据库服务
*   **ORM/驱动**: pg (node-postgres) - Node.js 的 PostgreSQL 客户端
*   **认证安全**:
    *   `jsonwebtoken` (JWT) - 无状态身份验证
    *   `bcryptjs` - 密码哈希加密
*   **中间件**:
    *   `multer` - 处理 `multipart/form-data` 类型的文件上传
    *   `morgan` - HTTP 请求日志记录
    *   `cors` - 跨域资源共享处理
    *   `dotenv` - 环境变量管理
*   **开发工具**: `nodemon` - 开发环境自动重启服务

### 0.2 前端对接技术 (Frontend Integration)
*   **移动端框架**: Flutter (Dart)
*   **网络请求**: `http` 包 - 处理 RESTful API 通信
*   **本地存储**: `shared_preferences` - 持久化存储 JWT Token 和用户状态
*   **文件操作**:
    *   `path_provider` - 获取设备文件系统路径
    *   `image_picker` - 图片/文件选择
    *   `share_plus` - 调用系统分享功能

---

## 1. 数据库设计 (Database Design)

### 1.1 需求分析 (Requirements Analysis)
本项目旨在构建一个支持多终端互联的运动健康应用后端。核心数据需求如下：
1.  **用户中心**：需要统一的账户体系（用户名/密码/头像）以支持多端同步。
2.  **运动资源库**：存储官方推荐的运动项目（如跑步、游泳）及其详细元数据（卡路里、时长、难度、指导步骤等），并支持分类管理。
3.  **用户交互数据**：
    *   **收藏**：用户可以收藏喜欢的运动项目。
    *   **历史记录**：记录用户每次运动的详细数据（时长、消耗、日期）。
4.  **数据同步服务**：用户在移动端生成的传感器数据文件（如 CSV/JSON）需上传至云端备份，并支持多端下载。

### 1.2 概念模型与 ER 图 (ER Diagram)

使用 Mermaid 语法描述实体关系：

```mermaid
erDiagram
    User ||--o{ UserFavorite : has
    User ||--o{ WorkoutHistory : records
    User ||--o{ SensorRecord : uploads
    Sport ||--o{ UserFavorite : is_in
    Sport ||--o{ WorkoutHistory : refers_to
    Sport ||--o{ SportCategory : belongs_to
    Category ||--o{ SportCategory : contains

    User {
        int id PK
        string username
        string password_hash
        string avatar
        timestamp created_at
    }

    Sport {
        string id PK
        string name
        int calories
        int duration
        string difficulty
        jsonb benefits
        jsonb instructions
    }

    Category {
        string id PK
        string name
    }

    WorkoutHistory {
        int id PK
        int user_id FK
        string sport_id FK
        int duration
        int calories_burned
        timestamp date
    }

    SensorRecord {
        int id PK
        int user_id FK
        string file_name
        string file_path
        string file_type
        int file_size
    }
```

### 1.3 关系建模 (Relational Modeling)

基于 PostgreSQL 的物理表结构设计：

#### 1. 用户表 (`users`)
| 字段名 | 类型 | 约束 | 说明 |
| :--- | :--- | :--- | :--- |
| `id` | SERIAL | PRIMARY KEY | 自增主键 |
| `username` | VARCHAR(50) | UNIQUE, NOT NULL | 用户名 |
| `password_hash` | VARCHAR(255) | NOT NULL | Bcrypt 加密后的密码 |
| `avatar` | VARCHAR(255) | - | 头像路径 |
| `created_at` | TIMESTAMP | DEFAULT NOW() | 注册时间 |

#### 2. 运动项目表 (`sports`)
| 字段名 | 类型 | 约束 | 说明 |
| :--- | :--- | :--- | :--- |
| `id` | VARCHAR(50) | PRIMARY KEY | 字符串 ID (如 'running') |
| `name` | VARCHAR(100) | NOT NULL | 运动名称 |
| `calories` | INTEGER | - | 预估卡路里 |
| `duration` | INTEGER | - | 建议时长 (分钟) |
| `difficulty` | VARCHAR(20) | - | 难度等级 |
| `benefits` | JSONB | - | 益处列表 |
| `instructions` | JSONB | - | 指导步骤 |

#### 3. 运动历史表 (`workout_history`)
| 字段名 | 类型 | 约束 | 说明 |
| :--- | :--- | :--- | :--- |
| `id` | SERIAL | PRIMARY KEY | 主键 |
| `user_id` | INTEGER | FK (users) | 关联用户 |
| `sport_id` | VARCHAR(50) | FK (sports) | 关联运动 |
| `duration` | INTEGER | - | 实际运动时长 |
| `calories_burned` | INTEGER | - | 实际消耗 |
| `date` | TIMESTAMP | DEFAULT NOW() | 运动时间 |

#### 4. 传感器数据记录表 (`sensor_records`)
| 字段名 | 类型 | 约束 | 说明 |
| :--- | :--- | :--- | :--- |
| `id` | SERIAL | PRIMARY KEY | 主键 |
| `user_id` | INTEGER | FK (users) | 关联用户 |
| `file_name` | VARCHAR(255) | NOT NULL | 存储在服务器上的文件名 |
| `original_name` | VARCHAR(255) | NOT NULL | 原始文件名 |
| `file_path` | VARCHAR(255) | NOT NULL | 相对存储路径 |
| `file_size` | INTEGER | - | 文件大小 (字节) |
| `created_at` | TIMESTAMP | DEFAULT NOW() | 上传时间 |

---

## 2. 数据库部署 (Deployment)

本项目采用 Docker 容器化部署 PostgreSQL，确保环境一致性。

### 2.1 启动命令
步骤 1: 初始化 Node.js 依赖 请在 node_backend 目录下安装必要的依赖包（记得挂梯子）：
```bash
npm install express pg cors dotenv bcryptjs jsonwebtoken morgan
npm install --save-dev nodemon
```
步骤 2: 启动 PostgreSQL 数据库容器 请运行以下 Docker 命令来部署数据库（密码设为 password ，数据库名为 sports_db ）：
```bash
docker run --name flutter_sports_db \
  -e POSTGRES_USER=admin \
  -e POSTGRES_PASSWORD=password \
  -e POSTGRES_DB=sports_db \
  -p 5432:5432 \
  -d postgres
```

### 2.2 连接配置 (`.env`)
可以使用Android Studio 的 Database Navigator工具插件查询数据库
```ini
DB_USER=admin
DB_PASSWORD=password
DB_HOST=localhost
DB_PORT=5432
DB_NAME=sports_db
```

### 2.3 初始化机制

在 node_backend 目录下运行:
```ini
npm run dev
```
项目启动时 (`index.js`) 会自动检测并执行 `src/models/init.sql` 和 `src/models/update_sensor_table.sql`，自动完成建表和基础数据（如推荐运动列表）的插入。

---

## 3. API 接口文档 (API Documentation)

**基础信息**：
*   **Base URL**: `http://<服务器IP>:3000/api`(本地电脑ip)
*   **认证方式**: Bearer Token (JWT)
*   **响应格式**: JSON

### 3.1 认证模块 (Auth)
| 方法 | 路径 | 描述 | 参数 (Body) |
| :--- | :--- | :--- | :--- |
| POST | `/auth/register` | 用户注册 | `{username, password}` |
| POST | `/auth/login` | 用户登录 | `{username, password}` |

### 3.2 运动资源 (Sports)
| 方法 | 路径 | 描述 | 参数 (Query) |
| :--- | :--- | :--- | :--- |
| GET | `/sports` | 获取所有运动 | `?category=cardio` (可选筛选) |
| GET | `/sports/:id` | 获取运动详情 | - |
| GET | `/sports/categories/all` | 获取所有分类 | - |

### 3.3 用户数据 (User)
**注意**：以下接口均需在 Header 中携带 `Authorization: Bearer <token>`

| 方法 | 路径 | 描述 | 参数 |
| :--- | :--- | :--- | :--- |
| GET | `/user/profile` | 获取个人档案(含收藏) | - |
| PUT | `/user/profile` | 更新头像 | `{avatar}` |
| POST | `/user/favorites` | 添加收藏 | `{sportId}` |
| DELETE | `/user/favorites/:id` | 取消收藏 | - |
| GET | `/user/history` | 获取运动历史 | - |
| POST | `/user/history` | 添加运动记录 | `{sportId, duration, caloriesBurned}` |

### 3.4 数据同步 (Records)
**注意**：用于处理 `.json/.csv` 传感器文件

| 方法 | 路径 | 描述 | 参数/类型 |
| :--- | :--- | :--- | :--- |
| POST | `/user/records/upload` | 上传文件 | `multipart/form-data` (key: file) |
| GET | `/user/records` | 获取文件列表 | - |
| GET | `/user/records/:id/download` | **下载文件** | 返回二进制流 |
| DELETE | `/user/records/:id` | 删除文件 | - |
