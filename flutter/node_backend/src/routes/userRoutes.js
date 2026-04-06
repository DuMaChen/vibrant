const express = require('express');
const router = express.Router();
const userController = require('../controllers/userController');
const recordController = require('../controllers/recordController');
const analysisController = require('../controllers/analysisController');
const authenticateToken = require('../middleware/authMiddleware');
const { upload, uploadChunk } = require('../middleware/uploadMiddleware');

// 所有用户相关路由都需要认证
router.use(authenticateToken);

// 个人档案
router.get('/profile', userController.getProfile);
router.put('/profile', userController.updateProfile);

// 收藏管理
router.post('/favorites', userController.addFavorite);
router.delete('/favorites/:sportId', userController.removeFavorite);

// 运动历史
router.get('/history', userController.getHistory);
router.post('/history', userController.addHistory);

// 传感器数据文件管理 (新增)
router.post('/records/upload', upload.single('file'), recordController.uploadRecord);
router.post('/records/chunk', uploadChunk.single('chunkData'), recordController.uploadChunk);
router.post('/records/merge', recordController.mergeChunks);
router.get('/records', recordController.getRecords);
router.get('/records/:id/download', recordController.downloadRecord); // 新增下载路由
router.delete('/records/:id', recordController.deleteRecord);

// 运动分析 (新增)
router.get('/analysis/summary', analysisController.getSummary);
router.get('/analysis/home', analysisController.getHomeData);

module.exports = router;
