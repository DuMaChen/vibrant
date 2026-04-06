const db = require('../config/db');

/**
 * 获取所有运动项目
 * 支持按分类筛选: ?category=cardio
 * @route GET /api/sports
 */
exports.getAllSports = async (req, res) => {
  const { category } = req.query;

  try {
    let queryText = 'SELECT * FROM sports';
    let queryParams = [];

    if (category) {
      // 联表查询筛选分类
      queryText = `
        SELECT s.* FROM sports s
        JOIN sport_categories sc ON s.id = sc.sport_id
        WHERE sc.category_id = $1
      `;
      queryParams = [category];
    }

    const result = await db.query(queryText, queryParams);
    res.json(result.rows);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取运动列表失败' });
  }
};

/**
 * 获取特定运动详情
 * @route GET /api/sports/:id
 */
exports.getSportById = async (req, res) => {
  const { id } = req.params;

  try {
    const result = await db.query('SELECT * FROM sports WHERE id = $1', [id]);

    if (result.rows.length === 0) {
      return res.status(404).json({ message: '未找到该运动项目' });
    }

    res.json(result.rows[0]);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取运动详情失败' });
  }
};

/**
 * 获取所有运动分类
 * @route GET /api/sports/categories/all
 */
exports.getAllCategories = async (req, res) => {
  try {
    const result = await db.query('SELECT * FROM categories');
    res.json(result.rows);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取分类列表失败' });
  }
};
