const express = require('express');
const multer = require('multer');
const path = require('path');
const fs = require('fs');

// 确保上传目录存在
const uploadDir = path.join(__dirname, '../../uploads');
if (!fs.existsSync(uploadDir)) {
  fs.mkdirSync(uploadDir, { recursive: true });
}

// 配置 Multer 存储
const storage = multer.diskStorage({
  destination: function (req, file, cb) {
    cb(null, uploadDir);
  },
  filename: function (req, file, cb) {
    // 生成唯一文件名: timestamp-random.ext
    const uniqueSuffix = Date.now() + '-' + Math.round(Math.random() * 1E9);
    cb(null, uniqueSuffix + path.extname(file.originalname));
  }
});

// 文件过滤器
const fileFilter = (req, file, cb) => {
  // 只允许上传数据文件 (json, csv, txt)
  const allowedTypes = ['.json', '.csv', '.txt'];
  const ext = path.extname(file.originalname).toLowerCase();
  
  if (allowedTypes.includes(ext)) {
    cb(null, true);
  } else {
    cb(new Error('不支持的文件类型。仅支持 .json, .csv, .txt'), false);
  }
};

const upload = multer({ 
  storage: storage,
  fileFilter: fileFilter,
  limits: {
    fileSize: 10 * 1024 * 1024 // 限制 10MB
  }
});

// 为分片上传配置临时存储
const tempDir = path.join(__dirname, '../../uploads/temp');
if (!fs.existsSync(tempDir)) {
  fs.mkdirSync(tempDir, { recursive: true });
}

const chunkStorage = multer.diskStorage({
  destination: function (req, file, cb) {
    cb(null, tempDir);
  },
  filename: function (req, file, cb) {
    const { fileMD5, chunkIndex } = req.body;
    if (fileMD5 && chunkIndex !== undefined) {
      cb(null, `${fileMD5}-${chunkIndex}`);
    } else {
      cb(null, `temp-${Date.now()}-${Math.round(Math.random() * 1E9)}`);
    }
  }
});

const uploadChunk = multer({
  storage: chunkStorage,
  limits: {
    fileSize: 5 * 1024 * 1024 // 每片最大 5MB
  }
});

module.exports = { upload, uploadChunk };
