const bcrypt = require('bcryptjs');
const jwt = require('jsonwebtoken');
const db = require('../config/db');

/**
 * 用户注册
 * @route POST /api/auth/register
 */
exports.register = async (req, res) => {
  const { username, password } = req.body;

  // 输入验证
  if (!username || !password) {
    return res.status(400).json({ message: '用户名和密码均为必填项' });
  }

  try {
    // 检查用户名是否已存在
    const userCheck = await db.query('SELECT * FROM users WHERE username = $1', [username]);
    if (userCheck.rows.length > 0) {
      return res.status(409).json({ message: '用户名已存在' });
    }

    // 密码哈希处理
    const salt = await bcrypt.genSalt(10);
    const hashedPassword = await bcrypt.hash(password, salt);

    // 插入新用户
    const newUser = await db.query(
      'INSERT INTO users (username, password_hash) VALUES ($1, $2) RETURNING id, username, created_at',
      [username, hashedPassword]
    );

    // 生成 JWT Token
    const token = jwt.sign({ id: newUser.rows[0].id, username: newUser.rows[0].username }, process.env.JWT_SECRET, {
      expiresIn: '24h',
    });

    res.status(201).json({
      message: '注册成功',
      user: newUser.rows[0],
      token,
    });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '服务器内部错误' });
  }
};

/**
 * 用户登录
 * @route POST /api/auth/login
 */
exports.login = async (req, res) => {
  const { username, password } = req.body;

  if (!username || !password) {
    return res.status(400).json({ message: '请输入用户名和密码' });
  }

  try {
    // 查找用户
    const result = await db.query('SELECT * FROM users WHERE username = $1', [username]);
    
    if (result.rows.length === 0) {
      return res.status(401).json({ message: '用户名或密码错误' });
    }

    const user = result.rows[0];

    // 验证密码
    const isMatch = await bcrypt.compare(password, user.password_hash);
    if (!isMatch) {
      return res.status(401).json({ message: '用户名或密码错误' });
    }

    // 生成 JWT Token
    const token = jwt.sign({ id: user.id, username: user.username }, process.env.JWT_SECRET, {
      expiresIn: '24h',
    });

    res.json({
      message: '登录成功',
      user: {
        id: user.id,
        username: user.username,
        avatar: user.avatar,
      },
      token,
    });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '服务器内部错误' });
  }
};
