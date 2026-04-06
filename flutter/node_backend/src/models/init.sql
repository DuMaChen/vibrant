-- 初始化数据库表结构

-- 启用 UUID 扩展（如果需要使用 UUID 作为主键）
CREATE EXTENSION IF NOT EXISTS "uuid-ossp";

-- 1. 用户表 (Users)
CREATE TABLE IF NOT EXISTS users (
    id SERIAL PRIMARY KEY,
    username VARCHAR(50) UNIQUE NOT NULL,
    password_hash VARCHAR(255) NOT NULL,
    avatar VARCHAR(255),
    created_at TIMESTAMP WITH TIME ZONE DEFAULT CURRENT_TIMESTAMP
);

-- 2. 运动分类表 (Categories)
CREATE TABLE IF NOT EXISTS categories (
    id VARCHAR(50) PRIMARY KEY, -- 例如 'cardio', 'strength'
    name VARCHAR(100) NOT NULL
);

-- 3. 运动项目表 (Sports)
CREATE TABLE IF NOT EXISTS sports (
    id VARCHAR(50) PRIMARY KEY, -- 例如 'running', 'swimming'
    name VARCHAR(100) NOT NULL,
    description TEXT,
    icon VARCHAR(50),
    color VARCHAR(20),
    calories INTEGER, -- 每单位时间的卡路里消耗
    duration INTEGER, -- 建议持续时间 (分钟)
    difficulty VARCHAR(20), -- '初级', '中级', '高级'
    equipment VARCHAR(255),
    benefits JSONB, -- 益处列表
    instructions JSONB, -- 指导步骤
    tips JSONB -- 提示列表
);

-- 4. 运动项目与分类关联表 (SportCategories)
CREATE TABLE IF NOT EXISTS sport_categories (
    sport_id VARCHAR(50) REFERENCES sports(id) ON DELETE CASCADE,
    category_id VARCHAR(50) REFERENCES categories(id) ON DELETE CASCADE,
    PRIMARY KEY (sport_id, category_id)
);

-- 5. 用户收藏表 (UserFavorites)
CREATE TABLE IF NOT EXISTS user_favorites (
    user_id INTEGER REFERENCES users(id) ON DELETE CASCADE,
    sport_id VARCHAR(50) REFERENCES sports(id) ON DELETE CASCADE,
    created_at TIMESTAMP WITH TIME ZONE DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (user_id, sport_id)
);

-- 6. 运动历史记录表 (WorkoutHistory)
CREATE TABLE IF NOT EXISTS workout_history (
    id SERIAL PRIMARY KEY,
    user_id INTEGER REFERENCES users(id) ON DELETE CASCADE,
    sport_id VARCHAR(50) REFERENCES sports(id) ON DELETE SET NULL,
    date TIMESTAMP WITH TIME ZONE DEFAULT CURRENT_TIMESTAMP,
    duration INTEGER, -- 实际运动时长 (分钟)
    calories_burned INTEGER, -- 实际消耗卡路里
    notes TEXT -- 备注
);

-- 插入初始分类数据 (如果不存在)
INSERT INTO categories (id, name) VALUES
('cardio', '有氧运动'),
('strength', '力量训练'),
('flexibility', '柔韧性训练')
ON CONFLICT (id) DO NOTHING;

-- 插入初始运动数据示例 (部分数据，完整数据需从 JSON 迁移)
INSERT INTO sports (id, name, description, icon, color, calories, duration, difficulty, equipment, benefits, instructions, tips) VALUES
('running', '跑步', '有氧运动，增强心肺功能，燃烧脂肪', 'directions_run', '0xFF2196F3', 300, 30, '初级', '跑鞋', '["增强心肺功能", "燃烧脂肪", "提高耐力", "释放压力"]', '["选择合适的跑鞋和运动服装", "进行5-10分钟热身运动", "保持匀速跑步，注意呼吸节奏", "跑步结束后进行拉伸放松"]', '["初学者建议从慢跑开始", "保持正确的跑步姿势", "选择合适的跑步路线", "注意补充水分"]'),
('swimming', '游泳', '全身运动，低冲击，适合各年龄段', 'pool', '0xFF4CAF50', 400, 45, '中级', '泳衣、泳镜、泳帽', '["全身肌肉锻炼", "低关节冲击", "提高肺活量", "塑造体型"]', '["准备合适的游泳装备", "进行岸上热身运动", "下水前适应水温", "选择适合的泳姿进行练习", "游泳结束后进行放松"]', '["初学者可从浅水区开始", "注意游泳安全", "保持正确的呼吸节奏", "循序渐进增加游泳距离"]'),
('cycling', '骑行', '户外运动，锻炼腿部肌肉，享受自然', 'directions_bike', '0xFFFF9800', 500, 60, '初级', '自行车、头盔、护具', '["锻炼腿部肌肉", "提高心肺功能", "环保出行", "欣赏风景"]', '["检查自行车状态", "佩戴安全装备", "选择合适的骑行路线", "保持适当的骑行速度", "注意交通安全"]', '["选择平坦路段开始", "保持正确的骑行姿势", "定期检查自行车", "携带必要的修理工具"]'),
('fitness', '健身', '力量训练，塑造肌肉线条，提高基础代谢', 'fitness_center', '0xFF9C27B0', 350, 50, '中级', '哑铃、杠铃、健身器械', '["增强肌肉力量", "塑造身材", "提高基础代谢", "改善体态"]', '["制定合理的训练计划", "进行充分的热身运动", "选择适当的重量", "保持正确的动作姿势", "训练后进行拉伸放松"]', '["初学者建议寻求专业指导", "循序渐进增加训练强度", "注意动作标准性", "合理安排休息时间"]'),
('yoga', '瑜伽', '身心平衡，提高柔韧性，缓解压力', 'self_improvement', '0xFFE91E63', 200, 60, '初级', '瑜伽垫、瑜伽砖、拉伸带', '["提高柔韧性", "改善体态", "缓解压力", "增强平衡感"]', '["选择安静的练习环境", "准备瑜伽垫和道具", "从基础体式开始", "注意呼吸配合", "保持动作的稳定性"]', '["不要勉强做高难度动作", "保持深长的呼吸", "专注于当下的感受", "定期参加瑜伽课程"]'),
('hiking', '徒步', '户外探索，亲近自然，锻炼耐力', 'hiking', '0xFF795548', 250, 120, '初级', '登山鞋、背包、登山杖', '["锻炼耐力", "亲近自然", "释放压力", "增强腿部力量"]', '["选择合适的徒步路线", "准备必要的装备", "检查天气情况", "保持稳定的步伐", "注意安全和环保"]', '["从短距离开始", "携带足够的水和食物", "告知他人行程计划", "尊重自然环境"]')
ON CONFLICT (id) DO NOTHING;

-- 关联分类
INSERT INTO sport_categories (sport_id, category_id) VALUES
('running', 'cardio'),
('swimming', 'cardio'),
('cycling', 'cardio'),
('hiking', 'cardio'),
('fitness', 'strength'),
('yoga', 'flexibility')
ON CONFLICT (sport_id, category_id) DO NOTHING;

-- 7. 传感器数据文件记录表 (SensorRecords)
CREATE TABLE IF NOT EXISTS sensor_records (
    id SERIAL PRIMARY KEY,
    user_id INTEGER REFERENCES users(id) ON DELETE CASCADE,
    file_name VARCHAR(255) NOT NULL,
    original_name VARCHAR(255) NOT NULL,
    file_path VARCHAR(255) NOT NULL,
    file_size INTEGER, -- 字节
    file_type VARCHAR(50), -- json, csv, etc.
    description TEXT,
    created_at TIMESTAMP WITH TIME ZONE DEFAULT CURRENT_TIMESTAMP
);

-- 8. 传感器数据分析结果表 (SensorAnalysis)
-- 每次上传每种运动类型存一条记录
CREATE TABLE IF NOT EXISTS sensor_analysis (
    id SERIAL PRIMARY KEY,
    record_id INTEGER REFERENCES sensor_records(id) ON DELETE CASCADE,
    user_id INTEGER REFERENCES users(id) ON DELETE CASCADE,
    activity_type VARCHAR(50) NOT NULL,      -- 运动类型
    duration_seconds INTEGER DEFAULT 0,       -- 该类型时长（秒）
    sample_count INTEGER DEFAULT 0,           -- 该类型数据条数
    percentage FLOAT DEFAULT 0,               -- 占比（%）
    confidence FLOAT DEFAULT 0,               -- 平均置信度
    analyzed_at TIMESTAMP WITH TIME ZONE DEFAULT CURRENT_TIMESTAMP
);
