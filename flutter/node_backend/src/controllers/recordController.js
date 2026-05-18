const db = require('../config/db');
const path = require('path');
const fs = require('fs');
const crypto = require('crypto');
const analysisController = require('./analysisController');

/**
 * 分片上传接口
 * @route POST /api/user/records/chunk
 */
exports.uploadChunk = async (req, res) => {
  const { fileMD5, chunkIndex } = req.body;
  if (!req.file || !fileMD5 || chunkIndex === undefined) {
    return res.status(400).json({ message: '缺少分片参数' });
  }
  const tempDir = path.join(__dirname, '../../uploads/temp');
  const targetName = `${fileMD5}-${chunkIndex}`;
  const targetPath = path.join(tempDir, targetName);
  if (req.file.path !== targetPath) {
    fs.renameSync(req.file.path, targetPath);
  }
  res.status(200).json({ message: `分片 ${chunkIndex} 上传成功` });
};

/**
 * 合并分片接口
 * @route POST /api/user/records/merge
 */
exports.mergeChunks = async (req, res) => {
  const userId = req.user.id;
  const { fileMD5, totalChunks, originalName, description } = req.body;
  
  if (!fileMD5 || !totalChunks || !originalName) {
    return res.status(400).json({ message: '缺少合并参数' });
  }

  try {
    const tempDir = path.join(__dirname, '../../uploads/temp');
    const uploadDir = path.join(__dirname, '../../uploads');
    
    // 生成最终文件名
    const ext = path.extname(originalName);
    const uniqueFilename = `${Date.now()}-${Math.round(Math.random() * 1E9)}${ext}`;
    const targetFilePath = path.join(uploadDir, uniqueFilename);
    const writeStream = fs.createWriteStream(targetFilePath);

    // 顺序读取合并所有分片
    for (let i = 0; i < totalChunks; i++) {
      const chunkPath = path.join(tempDir, `${fileMD5}-${i}`);
      if (!fs.existsSync(chunkPath)) {
        writeStream.end();
        if (fs.existsSync(targetFilePath)) fs.unlinkSync(targetFilePath);
        return res.status(400).json({ message: `分片 ${i} 丢失，合并失败` });
      }

      // 等待单个切片写入完毕
      await new Promise((resolve, reject) => {
        const readStream = fs.createReadStream(chunkPath);
        readStream.on('end', () => {
          fs.unlinkSync(chunkPath); // 删除已合并的切片
          resolve();
        });
        readStream.on('error', reject);
        readStream.pipe(writeStream, { end: false });
      });
    }

    writeStream.end();

    // 等待文件写入完成并校验 MD5
    await new Promise((resolve, reject) => {
      writeStream.on('finish', resolve);
      writeStream.on('error', reject);
    });

    const hashSum = crypto.createHash('md5');
    const readTargetStream = fs.createReadStream(targetFilePath);
    
    const mergedFileMD5 = await new Promise((resolve, reject) => {
      readTargetStream.on('data', chunk => hashSum.update(chunk));
      readTargetStream.on('end', () => resolve(hashSum.digest('hex')));
      readTargetStream.on('error', reject);
    });

    if (mergedFileMD5.toLowerCase() !== fileMD5.toLowerCase()) {
      fs.unlinkSync(targetFilePath);
      return res.status(400).json({ message: 'MD5校验不一致，合并失败' });
    }

    const size = fs.statSync(targetFilePath).size;
    const fileType = ext.substring(1);
    const relativePath = path.relative(path.join(__dirname, '../../'), targetFilePath).replace(/\\/g, '/');

    // 存入数据库
    const result = await db.query(
      `INSERT INTO sensor_records (user_id, file_name, original_name, file_path, file_size, file_type, description)
       VALUES ($1, $2, $3, $4, $5, $6, $7)
       RETURNING *`,
      [userId, uniqueFilename, originalName, relativePath, size, fileType, description]
    );

    const record = result.rows[0];
    
    // 异步或同步执行分析
    let analysisResult = null;
    try {
      analysisResult = await analysisController.analyzeRecord(record.id);
    } catch (analysisErr) {
      console.error(`[mergeChunks] 分析失败:`, analysisErr.message);
    }

    res.status(201).json({ 
      message: analysisResult ? '文件合并并分析成功' : '文件合并成功，分析失败', 
      record,
      analysis: analysisResult
    });

  } catch (err) {
    console.error('[mergeChunks] 合并失败:', err);
    res.status(500).json({ message: '文件合并失败', error: err.message });
  }
};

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

    console.log(`[uploadRecord] 用户 ${userId} 上传文件: ${originalname}, 类型: ${fileType}, 大小: ${size} 字节`);

    const result = await db.query(
      `INSERT INTO sensor_records (user_id, file_name, original_name, file_path, file_size, file_type, description)
       VALUES ($1, $2, $3, $4, $5, $6, $7)
       RETURNING *`,
      [userId, filename, originalname, relativePath, size, fileType, description]
    );

    const record = result.rows[0];
    console.log(`[uploadRecord] 数据库记录创建成功, ID: ${record.id}`);

    // 同步执行数据分析
    let analysisResult = null;
    try {
      console.log(`[uploadRecord] 开始分析数据, record_id: ${record.id}`);
      analysisResult = await analysisController.analyzeRecord(record.id);
      console.log(`[uploadRecord] 分析完成:`, analysisResult);
    } catch (analysisErr) {
      console.error(`[uploadRecord] 分析失败:`, analysisErr.message);
      // 分析失败不影响上传结果，但返回错误信息
    }

    res.status(201).json({ 
      message: analysisResult ? '文件上传并分析成功' : '文件上传成功，分析失败', 
      record,
      analysis: analysisResult
    });
  } catch (err) {
    console.error('[uploadRecord] 上传失败:', err);
    // 如果数据库插入失败，尝试删除已上传的文件
    if (req.file) {
      fs.unlink(req.file.path, () => {});
    }
    res.status(500).json({ message: '文件上传失败', error: err.message });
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

    // 删除数据库记录（sensor_analysis 会通过 CASCADE 自动删除）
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
