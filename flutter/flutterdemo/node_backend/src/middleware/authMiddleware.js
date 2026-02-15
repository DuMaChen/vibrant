const jwt = require('jsonwebtoken');

/**
 * 验证 JWT Token 的中间件
 * 用于保护需要登录才能访问的路由
 */
const authenticateToken = (req, res, next) => {
  // 从请求头获取 token (格式: Bearer <token>)
  const authHeader = req.headers['authorization'];
  const token = authHeader && authHeader.split(' ')[1];

  if (token == null) {
    return res.status(401).json({ message: '未提供认证令牌' });
  }

  jwt.verify(token, process.env.JWT_SECRET, (err, user) => {
    if (err) {
      return res.status(403).json({ message: '令牌无效或已过期' });
    }
    // 将解码后的用户信息添加到请求对象中
    req.user = user;
    next();
  });
};

module.exports = authenticateToken;
