const db = require('../config/db');

/**
 * 获取用户个人档案 (包含收藏列表)
 * @route GET /api/user/profile
 */
exports.getProfile = async (req, res) => {
  const userId = req.user.id;
  console.log(`[getProfile] Request from user_id: ${userId}`);

  try {
    // 获取基本信息
    const userResult = await db.query('SELECT id, username, avatar, created_at FROM users WHERE id = $1', [userId]);
    
    if (userResult.rows.length === 0) {
      return res.status(404).json({ message: '用户不存在' });
    }

    const user = userResult.rows[0];

    // 获取收藏列表
    const favoritesResult = await db.query(`
      SELECT s.* FROM sports s
      JOIN user_favorites uf ON s.id = uf.sport_id
      WHERE uf.user_id = $1
    `, [userId]);

    user.favorites = favoritesResult.rows;

    // 获取最近的运动历史 (可选，如果前端希望在 profile 中直接展示部分历史)
    const historyResult = await db.query(`
      SELECT wh.*, s.name as sport_name, s.icon as sport_icon 
      FROM workout_history wh
      LEFT JOIN sports s ON wh.sport_id = s.id
      WHERE wh.user_id = $1
      ORDER BY wh.date DESC
      LIMIT 5
    `, [userId]);
    
    user.recent_history = historyResult.rows;

    res.json(user);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取个人档案失败' });
  }
};

/**
 * 更新用户档案
 * @route PUT /api/user/profile
 */
exports.updateProfile = async (req, res) => {
  const userId = req.user.id;
  const { avatar } = req.body; // 目前只允许更新头像，后续可扩展

  try {
    const result = await db.query(
      'UPDATE users SET avatar = $1 WHERE id = $2 RETURNING id, username, avatar',
      [avatar, userId]
    );

    res.json({ message: '更新成功', user: result.rows[0] });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '更新失败' });
  }
};

/**
 * 添加收藏
 * @route POST /api/user/favorites
 */
exports.addFavorite = async (req, res) => {
  const userId = req.user.id;
  const { sportId } = req.body;

  if (!sportId) {
    return res.status(400).json({ message: 'sportId 为必填项' });
  }

  try {
    await db.query(
      'INSERT INTO user_favorites (user_id, sport_id) VALUES ($1, $2) ON CONFLICT DO NOTHING',
      [userId, sportId]
    );
    res.status(201).json({ message: '已添加到收藏' });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '添加收藏失败' });
  }
};

/**
 * 移除收藏
 * @route DELETE /api/user/favorites/:sportId
 */
exports.removeFavorite = async (req, res) => {
  const userId = req.user.id;
  const { sportId } = req.params;

  try {
    await db.query('DELETE FROM user_favorites WHERE user_id = $1 AND sport_id = $2', [userId, sportId]);
    res.json({ message: '已取消收藏' });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '取消收藏失败' });
  }
};

/**
 * 获取运动历史
 * @route GET /api/user/history
 */
exports.getHistory = async (req, res) => {
  const userId = req.user.id;

  try {
    const result = await db.query(`
      SELECT wh.*, s.name as sport_name, s.icon as sport_icon 
      FROM workout_history wh
      LEFT JOIN sports s ON wh.sport_id = s.id
      WHERE wh.user_id = $1
      ORDER BY wh.date DESC
    `, [userId]);

    res.json(result.rows);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取运动历史失败' });
  }
};

/**
 * 添加运动记录
 * @route POST /api/user/history
 */
exports.addHistory = async (req, res) => {
  const userId = req.user.id;
  const { sportId, duration, caloriesBurned, notes, date } = req.body;

  if (!sportId || !duration) {
    return res.status(400).json({ message: 'sportId 和 duration 为必填项' });
  }

  try {
    const result = await db.query(
      `INSERT INTO workout_history (user_id, sport_id, duration, calories_burned, notes, date)
       VALUES ($1, $2, $3, $4, $5, COALESCE($6, CURRENT_TIMESTAMP))
       RETURNING *`,
      [userId, sportId, duration, caloriesBurned, notes, date]
    );

    res.status(201).json({ message: '记录已保存', history: result.rows[0] });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '保存记录失败' });
  }
};
