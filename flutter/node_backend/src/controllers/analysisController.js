const db = require('../config/db');
const fs = require('fs');
const path = require('path');
const modelService = require('../services/modelService');

// 运动类型映射
const ACTIVITY_TYPES = {
  downstairs: '下楼梯',
  sitting: '坐着',
  stepping: '踏步',
  upstairs: '上楼梯',
  walking: '行走'
};

/**
 * 解析CSV格式的传感器数据
 * CSV格式: SensorID,pktSeq,dataFlag,sensorId,gyroX_raw,gyroY_raw,gyroZ_raw,accelX_raw,accelY_raw,accelZ_raw,gyroX_dps,gyroY_dps,gyroZ_dps,accelX_mg,accelY_mg,accelZ_mg,pitch,roll,yaw,timestamp,receivedTime
 */
function parseCSVData(content) {
  const lines = content.split('\n').filter(line => line.trim() && !line.startsWith('#'));
  if (lines.length < 2) {
    console.log(`[parseCSVData] 行数不足: ${lines.length}`);
    return [];
  }

  // 解析表头
  const headers = lines[0].split(',').map(h => h.trim());
  console.log(`[parseCSVData] 表头列数: ${headers.length}, 表头: ${headers.slice(0, 5).join(',')}...`);
  const data = [];

  for (let i = 1; i < lines.length; i++) {
    const values = lines[i].split(',');
    if (values.length >= 20) {  // 需要至少 20 列才能访问索引 19 (timestamp)
      const record = {
        sensorId: parseInt(values[0]) || 0,
        // gyro_dps: 索引 10-12
        gyroX_dps: parseFloat(values[10]) || 0,
        gyroY_dps: parseFloat(values[11]) || 0,
        gyroZ_dps: parseFloat(values[12]) || 0,
        // accel_mg: 索引 13-15
        accelX_mg: parseFloat(values[13]) || 0,
        accelY_mg: parseFloat(values[14]) || 0,
        accelZ_mg: parseFloat(values[15]) || 0,
        // timestamp: 索引 19
        timestamp: parseInt(values[19]) || 0
      };
      data.push(record);
    }
  }

  console.log(`[parseCSVData] 解析完成: ${data.length} 条数据`);
  if (data.length > 0) {
    console.log(`[parseCSVData] 第一条数据: timestamp=${data[0].timestamp}, gyro=(${data[0].gyroX_dps.toFixed(2)}, ${data[0].gyroY_dps.toFixed(2)}, ${data[0].gyroZ_dps.toFixed(2)}), accel=(${data[0].accelX_mg.toFixed(2)}, ${data[0].accelY_mg.toFixed(2)}, ${data[0].accelZ_mg.toFixed(2)})`);
  }

  return data;
}

/**
 * 解析JSON格式的传感器数据
 */
function parseJSONData(content) {
  try {
    const jsonData = JSON.parse(content);
    const data = [];

    if (jsonData.sensors) {
      Object.keys(jsonData.sensors).forEach(sensorKey => {
        const sensor = jsonData.sensors[sensorKey];
        if (sensor.data && Array.isArray(sensor.data)) {
          sensor.data.forEach(item => {
            data.push({
              sensorId: sensor.sensorId || 0,
              gyroX_dps: item.gyroscope?.x || 0,
              gyroY_dps: item.gyroscope?.y || 0,
              gyroZ_dps: item.gyroscope?.z || 0,
              accelX_mg: item.accelerometer?.x || 0,
              accelY_mg: item.accelerometer?.y || 0,
              accelZ_mg: item.accelerometer?.z || 0,
              timestamp: new Date(item.timestamp).getTime()
            });
          });
        }
      });
    }

    return data;
  } catch (e) {
    console.error('JSON解析错误:', e);
    return [];
  }
}

/**
 * 运动类型判断（支持 ML 模型和启发式规则）
 * @param {Array} data - 传感器数据数组
 * @param {boolean} useML - 是否使用 ML 模型，默认 true
 * @returns {Promise<Object>} - { type, confidence, details, activityDetails }
 */
async function classifyActivity(data, useML = true) {
  if (!data || data.length === 0) {
    return { type: 'sitting', confidence: 0.5, activityDetails: [] };
  }

  // 尝试使用 ML 模型预测
  if (useML && modelService.isModelReady()) {
    try {
      const mlResult = await modelService.classifyDataset(data);
      
      return {
        type: mlResult.dominantActivity,
        confidence: mlResult.avgConfidence,
        details: mlResult.summary,
        activityDetails: mlResult.activityDetails,
        activityCounts: mlResult.activityCounts,
        totalSamples: mlResult.totalSamples,
        totalDurationSeconds: mlResult.totalDurationSeconds,
        method: 'ml'
      };
    } catch (err) {
      console.warn('[analysisController] ML 预测失败，回退到启发式规则:', err.message);
    }
  }

  // 回退到启发式规则
  const heuristicResult = classifyActivityHeuristic(data);
  
  // 计算时长（从时间戳差值）
  let minTime = Infinity;
  let maxTime = -Infinity;
  data.forEach(d => {
    if (d.timestamp !== undefined && d.timestamp !== null) {
      if (d.timestamp < minTime) minTime = d.timestamp;
      if (d.timestamp > maxTime) maxTime = d.timestamp;
    }
  });
  const durationSeconds = maxTime > minTime 
    ? Math.round((maxTime - minTime) / 5000) 
    : data.length * 0.2;
  
  return {
    ...heuristicResult,
    activityDetails: [{
      activity: heuristicResult.type,
      count: data.length,
      percentage: 100,
      durationSeconds: durationSeconds,
      avgConfidence: heuristicResult.confidence
    }],
    totalDurationSeconds: durationSeconds,
    method: 'heuristic'
  };
}

/**
 * 启发式运动类型判断（Fallback）
 * 参考 ModelManager 中的逻辑
 */
function classifyActivityHeuristic(data) {
  if (!data || data.length === 0) {
    return { type: 'sitting', confidence: 0.5 };
  }

  // 计算加速度合成值的均值和标准差
  let accelMagnitudes = [];
  let gyroMagnitudes = [];

  data.forEach(d => {
    const accelMag = Math.sqrt(
      d.accelX_mg * d.accelX_mg +
      d.accelY_mg * d.accelY_mg +
      d.accelZ_mg * d.accelZ_mg
    );
    const gyroMag = Math.sqrt(
      d.gyroX_dps * d.gyroX_dps +
      d.gyroY_dps * d.gyroY_dps +
      d.gyroZ_dps * d.gyroZ_dps
    );
    accelMagnitudes.push(accelMag);
    gyroMagnitudes.push(gyroMag);
  });

  // 计算均值和标准差
  const accelMean = accelMagnitudes.reduce((a, b) => a + b, 0) / accelMagnitudes.length;
  const accelVariance = accelMagnitudes.reduce((sum, val) => sum + Math.pow(val - accelMean, 2), 0) / accelMagnitudes.length;
  const accelStd = Math.sqrt(accelVariance);

  const gyroMean = gyroMagnitudes.reduce((a, b) => a + b, 0) / gyroMagnitudes.length;
  const gyroVariance = gyroMagnitudes.reduce((sum, val) => sum + Math.pow(val - gyroMean, 2), 0) / gyroMagnitudes.length;
  const gyroStd = Math.sqrt(gyroVariance);

  // 计算Z轴加速度平均值（用于判断上下楼梯）
  const avgAccelZ = data.reduce((sum, d) => sum + d.accelZ_mg, 0) / data.length;
  const avgGyroX = data.reduce((sum, d) => sum + d.gyroX_dps, 0) / data.length;

  // 分类逻辑
  let activityType = 'sitting';
  let confidence = 0.6;

  // 静止状态：加速度和角速度变化都很小
  if (gyroMean < 5 && accelStd < 50) {
    activityType = 'sitting';
    confidence = 0.85;
  }
  // 运动状态
  else if (accelStd > 30) {
    // 角速度变化大，可能是楼梯运动
    if (gyroStd > 10) {
      // 通过Z轴加速度判断上下楼梯
      if (avgAccelZ > 50) {
        activityType = 'upstairs';
        confidence = 0.75;
      } else if (avgAccelZ < -50) {
        activityType = 'downstairs';
        confidence = 0.75;
      } else if (avgGyroX > 0) {
        activityType = 'upstairs';
        confidence = 0.7;
      } else {
        activityType = 'downstairs';
        confidence = 0.7;
      }
    }
    // 角速度变化较小
    else if (gyroMean > 3 && gyroMean < 15) {
      activityType = 'walking';
      confidence = 0.8;
    }
    // 角速度变化极小但有明显加速度变化
    else if (accelStd > 100) {
      activityType = 'stepping';
      confidence = 0.75;
    }
    // 默认为行走
    else {
      activityType = 'walking';
      confidence = 0.65;
    }
  }
  // 中等运动强度
  else {
    if (gyroMean > 5) {
      activityType = 'stepping';
      confidence = 0.7;
    } else {
      activityType = 'walking';
      confidence = 0.6;
    }
  }

  return { type: activityType, confidence };
}

/**
 * 分析传感器数据记录（内部方法）
 * @param {number} recordId - sensor_records 表的记录ID
 * @returns {Promise<Object>} - 分析结果
 */
async function analyzeRecord(recordId) {
  console.log(`[analyzeRecord] 开始分析记录 ID: ${recordId}`);
  
  try {
    // 获取记录信息
    const recordResult = await db.query(
      'SELECT * FROM sensor_records WHERE id = $1',
      [recordId]
    );

    if (recordResult.rows.length === 0) {
      throw new Error('记录不存在');
    }

    const record = recordResult.rows[0];
    console.log(`[analyzeRecord] 记录信息: user_id=${record.user_id}, original_name=${record.original_name}, file_path=${record.file_path}`);
    
    const filePath = path.join(__dirname, '../../', record.file_path);
    console.log(`[analyzeRecord] 文件绝对路径: ${filePath}`);

    // 检查文件是否存在
    if (!fs.existsSync(filePath)) {
      throw new Error('文件不存在: ' + filePath);
    }

    // 读取文件内容
    const content = fs.readFileSync(filePath, 'utf8');
    console.log(`[analyzeRecord] 文件大小: ${content.length} 字符`);
    
    let data = [];

    // 根据文件类型解析数据
    const ext = path.extname(record.original_name).toLowerCase();
    console.log(`[analyzeRecord] 文件扩展名: ${ext}`);
    
    if (ext === '.json') {
      data = parseJSONData(content);
    } else {
      // 默认按CSV格式解析
      data = parseCSVData(content);
    }

    if (data.length === 0) {
      throw new Error('无法解析传感器数据');
    }

    // 按时间戳排序
    data.sort((a, b) => a.timestamp - b.timestamp);

    // 进行运动类型分析（使用 ML 模型）
    console.log(`[analyzeRecord] 模型就绪状态: ${modelService.isModelReady()}`);
    const analysisResult = await classifyActivity(data, true);
    const { activityDetails, totalDurationSeconds, method } = analysisResult;

    console.log(`[analyzeRecord] 分析方法: ${method}, 数据条数: ${data.length}, 总时长: ${totalDurationSeconds}秒`);

    // 保存每种运动类型的分析结果到数据库
    const savedResults = [];
    for (const detail of activityDetails) {
      const dbResult = await db.query(
        `INSERT INTO sensor_analysis 
         (record_id, user_id, activity_type, duration_seconds, sample_count, percentage, confidence)
         VALUES ($1, $2, $3, $4, $5, $6, $7)
         RETURNING *`,
        [
          recordId,
          record.user_id,
          detail.activity,
          detail.durationSeconds,
          detail.count,
          detail.percentage,
          detail.avgConfidence
        ]
      );
      savedResults.push(dbResult.rows[0]);
      console.log(`  - ${detail.activity}: ${detail.durationSeconds}秒, ${detail.count}条, ${detail.percentage}%, 置信度${(detail.avgConfidence * 100).toFixed(1)}%`);
    }

    console.log(`[analyzeRecord] 分析完成，保存了 ${savedResults.length} 条结果`);
    return { recordId, totalSamples: data.length, totalDurationSeconds, activityDetails: savedResults };
  } catch (err) {
    console.error('[analyzeRecord] 分析记录失败:', err);
    throw err;
  }
}

/**
 * 获取运动分析汇总数据
 * GET /api/user/analysis/summary
 */
exports.getSummary = async (req, res) => {
  const userId = req.user.id;

  try {
    // 获取按运动类型汇总的数据（多次上传自动累加）
    const summaryResult = await db.query(
      `SELECT 
        activity_type,
        COUNT(*) as total_count,
        SUM(duration_seconds) as total_duration_seconds,
        SUM(sample_count) as total_samples,
        AVG(confidence) as avg_confidence
       FROM sensor_analysis
       WHERE user_id = $1
       GROUP BY activity_type
       ORDER BY total_duration_seconds DESC`,
      [userId]
    );

    // 获取总计数据
    const totalResult = await db.query(
      `SELECT 
        COUNT(DISTINCT record_id) as total_records,
        COALESCE(SUM(duration_seconds), 0) as total_duration_seconds,
        COALESCE(SUM(sample_count), 0) as total_samples
       FROM sensor_analysis
       WHERE user_id = $1`,
      [userId]
    );

    // 构建汇总数据
    const summary = summaryResult.rows.map(row => {
      const durationSeconds = parseInt(row.total_duration_seconds || 0);
      
      return {
        activity_type: row.activity_type,
        activity_name: ACTIVITY_TYPES[row.activity_type] || row.activity_type,
        total_count: parseInt(row.total_count),
        total_duration_seconds: durationSeconds,
        total_samples: parseInt(row.total_samples || 0),
        avg_confidence: parseFloat((row.avg_confidence || 0).toFixed(4))
      };
    });

    res.json({
      summary,
      total_records: parseInt(totalResult.rows[0].total_records || 0),
      total_duration_seconds: parseInt(totalResult.rows[0].total_duration_seconds || 0),
      total_samples: parseInt(totalResult.rows[0].total_samples || 0)
    });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取分析汇总失败' });
  }
};

/**
 * 获取首页运动分析数据（本周汇总）
 * GET /api/user/analysis/home
 */
exports.getHomeData = async (req, res) => {
  const userId = req.user.id;

  // 计算本周开始时间（周一 00:00:00）
  const weekStart = new Date();
  const dayOfWeek = weekStart.getDay();
  const daysToMonday = dayOfWeek === 0 ? 6 : dayOfWeek - 1; // 周日需要回退6天
  weekStart.setDate(weekStart.getDate() - daysToMonday);
  weekStart.setHours(0, 0, 0, 0);

  try {
    // 获取本周饼图数据（按运动类型汇总）
    const pieResult = await db.query(
      `SELECT 
        activity_type,
        SUM(duration_seconds) as duration
       FROM sensor_analysis
       WHERE user_id = $1 AND analyzed_at >= $2
       GROUP BY activity_type`,
      [userId, weekStart]
    );

    // 计算本周总时长
    const totalDuration = pieResult.rows.reduce((sum, row) => sum + parseInt(row.duration || 0), 0);

    // 构建饼图数据
    const pieChartData = pieResult.rows.map(row => {
      const duration = parseInt(row.duration || 0);
      const percentage = totalDuration > 0 ? ((duration / totalDuration) * 100).toFixed(1) : 0;
      return {
        type: row.activity_type,
        type_name: ACTIVITY_TYPES[row.activity_type] || row.activity_type,
        percentage: parseFloat(percentage),
        duration: duration
      };
    });

    // 获取本周最近活动记录
    const recentResult = await db.query(
      `SELECT 
        sa.*,
        sr.original_name,
        sr.created_at as record_created_at
       FROM sensor_analysis sa
       JOIN sensor_records sr ON sa.record_id = sr.id
       WHERE sa.user_id = $1 AND sa.analyzed_at >= $2
       ORDER BY sa.analyzed_at DESC
       LIMIT 10`,
      [userId, weekStart]
    );

    // 构建最近活动记录
    const recentActivities = recentResult.rows.map(row => {
      return {
        id: row.id,
        activity_type: row.activity_type,
        activity_name: ACTIVITY_TYPES[row.activity_type] || row.activity_type,
        confidence: parseFloat(row.confidence || 0),
        duration_seconds: parseInt(row.duration_seconds || 0),
        sample_count: parseInt(row.sample_count || 0),
        percentage: parseFloat(row.percentage || 0),
        analyzed_at: row.analyzed_at,
        original_name: row.original_name
      };
    });

    // 获取本周统计数据
    const weekResult = await db.query(
      `SELECT 
        COALESCE(SUM(duration_seconds), 0) as total_duration,
        COUNT(DISTINCT DATE(analyzed_at)) as active_days
       FROM sensor_analysis
       WHERE user_id = $1 AND analyzed_at >= $2`,
      [userId, weekStart]
    );

    const weekDuration = parseInt(weekResult.rows[0].total_duration || 0);

    const weeklyStats = {
      total_duration: weekDuration,
      active_days: parseInt(weekResult.rows[0].active_days || 0),
      week_start: weekStart.toISOString().split('T')[0]
    };

    res.json({
      pie_chart_data: pieChartData,
      recent_activities: recentActivities,
      weekly_stats: weeklyStats
    });
  } catch (err) {
    console.error(err);
    res.status(500).json({ message: '获取首页分析数据失败' });
  }
};

// 导出内部方法供其他模块使用
exports.analyzeRecord = analyzeRecord;
