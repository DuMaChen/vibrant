const db = require('../config/db');
const path = require('path');
const fs = require('fs');

/**
 * 上传传感器数据文件
 * @route POST /api/user/records/upload
 */
exports.uploadRecord = async (req, res) => {
  const userId = req.user.id;
  const { description } = req.body;

  if (!req.file) {
    return res.status(400).json({ message: '请选择要上传的文件' });
  }

  try {
    const { filename, originalname, path: filePath, size } = req.file;
    // 获取相对路径用于存储
    const relativePath = path.relative(path.join(__dirname, '../../'), filePath).replace(/\\/g, '/');
    const fileType = path.extname(originalname).substring(1); // 去掉点

    const result = await db.query(
      `INSERT INTO sensor_records (user_id, file_name, original_name, file_path, file_size, file_type, description)
       VALUES ($1, $2, $3, $4, $5, $6, $7)
       RETURNING *`,
      [userId, filename, originalname, relativePath, size, fileType, description]
    );

    res.status(201).json({ message: '文件上传成功', record: result.rows[0] });
  } catch (err) {
    console.error(err);
    // 如果数据库插入失败，尝试删除已上传的文件
    if (req.file) {
      fs.unlink(req.file.path, () => {});
    }
    res.status(500).json({ message: '文件上传失败' });
  }
};

/**
 * 下载传感器数据记录
 * @route GET /api/user/records/:id/download
 */
exports.downloadRecord = async (req, res) => {
  const userId = req.user.id;
  const { id } = req.params;

  try {
    const fileResult = await db.query(
      'SELECT file_path, original_name FROM sensor_records WHERE id = $1 AND user_id = $2',
      [id, userId]
    );

    if (fileResult.rows.length === 0) {
      return res.status(404).json({ message: '记录不存在' });
    }

    const { file_path, original_name } = fileResult.rows[0];
    const absolutePath = path.join(__dirname, '../../', file_path);

    if (!fs.existsSync(absolutePath)) {
      return res.status(404).json({ message: '文件在服务器上未找到' });
    }

    res.download(absolutePath, original_name);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '下载失败' });
  }
};
exports.getRecords = async (req, res) => {
  const userId = req.user.id;

  try {
    const result = await db.query(
      'SELECT * FROM sensor_records WHERE user_id = $1 ORDER BY created_at DESC',
      [userId]
    );
    res.json(result.rows);
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取记录列表失败' });
  }
};

/**
 * 删除传感器数据记录
 * @route DELETE /api/user/records/:id
 */
exports.deleteRecord = async (req, res) => {
  const userId = req.user.id;
  const { id } = req.params;

  try {
    // 先查询文件路径
    const fileResult = await db.query(
      'SELECT file_path FROM sensor_records WHERE id = $1 AND user_id = $2',
      [id, userId]
    );

    if (fileResult.rows.length === 0) {
      return res.status(404).json({ message: '记录不存在' });
    }

    const filePath = path.join(__dirname, '../../', fileResult.rows[0].file_path);

    // 删除数据库记录
    await db.query('DELETE FROM sensor_records WHERE id = $1 AND user_id = $2', [id, userId]);

    // 删除物理文件
    if (fs.existsSync(filePath)) {
      fs.unlink(filePath, (err) => {
        if (err) console.error('删除文件失败:', err);
      });
    }

    res.json({ message: '记录已删除' });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '删除记录失败' });
  }
};
