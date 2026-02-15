const express = require('express');
const router = express.Router();
const sportController = require('../controllers/sportController');

// 获取分类列表 (注意：需要放在 /:id 之前，否则会被 /:id 匹配到)
router.get('/categories/all', sportController.getAllCategories);

// 获取运动列表
router.get('/', sportController.getAllSports);

// 获取运动详情
router.get('/:id', sportController.getSportById);

module.exports = router;
