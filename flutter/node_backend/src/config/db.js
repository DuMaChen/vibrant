const { Pool } = require('pg');
require('dotenv').config();

// 创建 PostgreSQL 连接池
// 使用环境变量配置连接参数
const pool = new Pool({
  user: process.env.DB_USER,
  host: process.env.DB_HOST,
  database: process.env.DB_NAME,
  password: process.env.DB_PASSWORD,
  port: process.env.DB_PORT,
});

// 监听连接错误
pool.on('error', (err) => {
  console.error('Unexpected error on idle client', err);
  process.exit(-1);
});

// 导出查询方法
module.exports = {
  query: (text, params) => pool.query(text, params),
  pool,
};
