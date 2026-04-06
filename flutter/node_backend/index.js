const express = require('express');
const cors = require('cors');
const morgan = require('morgan');
const fs = require('fs');
const path = require('path');
const db = require('./src/config/db');
const modelService = require('./src/services/modelService');

require('dotenv').config();

const app = express();
const PORT = process.env.PORT || 3000;

// 中间件
app.use(cors()); // 允许跨域请求
app.use(express.json()); // 解析 JSON 请求体
app.use(morgan('dev')); // 日志记录

// 路由
const authRoutes = require('./src/routes/authRoutes');
const sportRoutes = require('./src/routes/sportRoutes');
const userRoutes = require('./src/routes/userRoutes');

app.use('/api/auth', authRoutes);
app.use('/api/sports', sportRoutes);
app.use('/api/user', userRoutes);

// 基础健康检查路由
app.get('/', (req, res) => {
  res.json({ message: 'Welcome to Sports API' });
});

// 初始化数据库函数
async function initDatabase() {
  try {
    const sqlPath = path.join(__dirname, 'src', 'models', 'init.sql');
    const sql = fs.readFileSync(sqlPath, 'utf8');
    
    // 读取新增的 sensor_records 表结构
    const sensorSqlPath = path.join(__dirname, 'src', 'models', 'update_sensor_table.sql');
    let sensorSql = '';
    if (fs.existsSync(sensorSqlPath)) {
      sensorSql = fs.readFileSync(sensorSqlPath, 'utf8');
    }

    console.log('正在初始化数据库表结构...');
    await db.query(sql);
    if (sensorSql) {
      await db.query(sensorSql);
    }
    console.log('数据库初始化完成');
  } catch (err) {
    console.error('数据库初始化失败:', err);
    // 注意：如果是连接失败，可能需要检查数据库服务是否启动
  }
}

// 初始化 TensorFlow.js 模型
async function initModel() {
  try {
    console.log('正在加载 TensorFlow.js 模型...');
    await modelService.initModel();
    console.log('TensorFlow.js 模型加载完成');
  } catch (err) {
    console.warn('TensorFlow.js 模型加载失败，将使用启发式规则作为备用:', err.message);
  }
}

// 启动服务器
app.listen(PORT, async () => {
  console.log(`服务器运行在 http://localhost:${PORT}`);
  // 尝试初始化数据库
  await initDatabase();
  // 初始化 TensorFlow.js 模型（异步，不阻塞启动）
  initModel().catch(err => console.error('模型初始化异常:', err));
});
