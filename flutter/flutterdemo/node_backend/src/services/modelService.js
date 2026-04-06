/**
 * TensorFlow.js 模型服务
 * 用于加载和管理运动分类模型，提供预测功能
 */

const tf = require('@tensorflow/tfjs');
const path = require('path');
const fs = require('fs');

// 模型文件路径
const MODEL_DIR = path.join(__dirname, '../../assets/models');
const MODEL_PATH = path.join(MODEL_DIR, 'final_tfjs_model/model.json');
const SCALER_PATH = path.join(MODEL_DIR, 'scaler_info.json');
const LABEL_MAP_PATH = path.join(MODEL_DIR, 'label_map.txt');

// 模型状态
let model = null;
let scalerInfo = null;
let labelMap = null;
let isInitializing = false;
let initPromise = null;

/**
 * 加载标签映射文件
 * 支持两种格式：
 * 1. "0: downstairs" (冒号分隔)
 * 2. "0,downstairs" (逗号分隔)
 */
function loadLabelMap() {
  if (labelMap) return labelMap;
  
  const content = fs.readFileSync(LABEL_MAP_PATH, 'utf8');
  const lines = content.trim().split('\n');
  labelMap = {};
  
  lines.forEach(line => {
    // 尝试冒号格式: "0: downstairs"
    let match = line.match(/(\d+):\s*(\w+)/);
    if (match) {
      labelMap[parseInt(match[1])] = match[2];
      return;
    }
    
    // 尝试逗号格式: "0,downstairs"
    match = line.match(/(\d+)\s*,\s*(\w+)/);
    if (match) {
      labelMap[parseInt(match[1])] = match[2];
    }
  });
  
  return labelMap;
}

/**
 * 转换 Keras 3 模型格式为 TensorFlow.js 兼容格式
 * 将 batch_shape 转换为 batchInputShape
 */
function convertKeras3ToTFJS(modelJSON) {
  // 深拷贝并转换
  const converted = JSON.parse(JSON.stringify(modelJSON));
  
  if (converted.modelTopology && converted.modelTopology.model_config) {
    const modelConfig = converted.modelTopology.model_config;
    
    // 处理 Sequential 模型
    if (modelConfig.class_name === 'Sequential' && modelConfig.config && modelConfig.config.layers) {
      modelConfig.config.layers = modelConfig.config.layers.map(layer => {
        if (layer.class_name === 'InputLayer' && layer.config && layer.config.batch_shape) {
          // 转换 batch_shape 为 batchInputShape
          layer.config.batchInputShape = layer.config.batch_shape;
          delete layer.config.batch_shape;
        }
        return layer;
      });
    }
  }
  
  return converted;
}

/**
 * 创建自定义 IOHandler 从文件系统加载模型
 * 解决 @tensorflow/tfjs 纯 JS 版本不支持 file:// 协议的问题
 */
function createNodeIOHandler(modelPath) {
  const modelDir = path.dirname(modelPath);
  
  return {
    load: async () => {
      // 读取 model.json
      const rawModelJSON = JSON.parse(fs.readFileSync(modelPath, 'utf8'));
      
      // 转换 Keras 3 格式为 TensorFlow.js 兼容格式
      const modelJSON = convertKeras3ToTFJS(rawModelJSON);
      
      // 读取权重文件
      const weightFiles = {};
      if (modelJSON.weightsManifest) {
        for (const group of modelJSON.weightsManifest) {
          for (const filePath of group.paths) {
            const fullPath = path.join(modelDir, filePath);
            const weightData = fs.readFileSync(fullPath);
            weightFiles[filePath] = weightData;
          }
        }
      }
      
      // 合并所有权重数据
      let totalSize = 0;
      for (const key in weightFiles) {
        totalSize += weightFiles[key].byteLength;
      }
      const weightData = new ArrayBuffer(totalSize);
      const weightView = new Uint8Array(weightData);
      let offset = 0;
      for (const key in weightFiles) {
        weightView.set(new Uint8Array(weightFiles[key].buffer || weightFiles[key]), offset);
        offset += weightFiles[key].byteLength;
      }
      
      return {
        modelTopology: modelJSON.modelTopology,
        format: modelJSON.format,
        generatedBy: modelJSON.generatedBy,
        convertedBy: modelJSON.convertedBy,
        weightsManifest: modelJSON.weightsManifest,
        weightSpecs: modelJSON.weightsManifest[0]?.weights || [],
        weightData: weightData
      };
    }
  };
}

/**
 * 初始化模型（单例模式）
 */
async function initModel() {
  if (model && scalerInfo) {
    return { model, scalerInfo, labelMap: loadLabelMap() };
  }
  
  if (isInitializing && initPromise) {
    return initPromise;
  }
  
  isInitializing = true;
  initPromise = (async () => {
    try {
      console.log('[ModelService] 开始加载 TensorFlow.js 模型...');
      
      // 使用自定义 IOHandler 加载模型
      const handler = createNodeIOHandler(MODEL_PATH);
      model = await tf.loadLayersModel(handler);
      console.log('[ModelService] 模型加载成功');
      
      // 加载标准化参数
      const scalerData = fs.readFileSync(SCALER_PATH, 'utf8');
      scalerInfo = JSON.parse(scalerData);
      console.log('[ModelService] 标准化参数加载成功:', scalerInfo);
      
      // 加载标签映射
      loadLabelMap();
      console.log('[ModelService] 标签映射加载成功:', labelMap);
      
      // 预热模型（首次推理较慢）
      const warmupTensor = tf.zeros([1, 6]);
      const warmupResult = model.predict(warmupTensor);
      warmupResult.dataSync();
      warmupTensor.dispose();
      warmupResult.dispose();
      console.log('[ModelService] 模型预热完成');
      
      isInitializing = false;
      return { model, scalerInfo, labelMap };
    } catch (err) {
      isInitializing = false;
      console.error('[ModelService] 模型初始化失败:', err);
      throw err;
    }
  })();
  
  return initPromise;
}

/**
 * 标准化传感器数据
 * @param {number[]} features - [gyroX, gyroY, gyroZ, accelX, accelY, accelZ]
 * @returns {number[]} 标准化后的特征
 */
function normalize(features) {
  if (!scalerInfo) {
    throw new Error('模型未初始化，请先调用 initModel()');
  }
  
  return features.map((val, i) => 
    (val - scalerInfo.mean[i]) / scalerInfo.std[i]
  );
}

/**
 * 预测单条传感器数据
 * @param {Object} sensorData - 传感器数据对象
 * @param {number} sensorData.gyroX_dps - 陀螺仪 X 轴 (度/秒)
 * @param {number} sensorData.gyroY_dps - 陀螺仪 Y 轴 (度/秒)
 * @param {number} sensorData.gyroZ_dps - 陀螺仪 Z 轴 (度/秒)
 * @param {number} sensorData.accelX_mg - 加速度 X 轴 (mg)
 * @param {number} sensorData.accelY_mg - 加速度 Y 轴 (mg)
 * @param {number} sensorData.accelZ_mg - 加速度 Z 轴 (mg)
 * @returns {Promise<Object>} 预测结果
 */
async function predict(sensorData) {
  await initModel();
  
  // 提取特征 (顺序: gyroX, gyroY, gyroZ, accelX, accelY, accelZ)
  const features = normalize([
    sensorData.gyroX_dps || 0,
    sensorData.gyroY_dps || 0,
    sensorData.gyroZ_dps || 0,
    sensorData.accelX_mg || 0,
    sensorData.accelY_mg || 0,
    sensorData.accelZ_mg || 0
  ]);
  
  // 创建张量并预测
  const tensor = tf.tensor2d([features], [1, 6]);
  const prediction = model.predict(tensor);
  const probabilities = await prediction.data();
  
  // 释放内存
  tensor.dispose();
  prediction.dispose();
  
  // 找到最大概率的类别
  const probArray = Array.from(probabilities);
  const maxIndex = probArray.indexOf(Math.max(...probArray));
  
  return {
    probabilities: probArray,
    predictedClass: maxIndex,
    predictedLabel: labelMap[maxIndex],
    confidence: probArray[maxIndex]
  };
}

/**
 * 批量预测传感器数据并统计结果
 * @param {Array<Object>} dataArray - 传感器数据数组
 * @returns {Promise<Object>} 分类结果统计
 */
async function classifyDataset(dataArray) {
  if (!dataArray || dataArray.length === 0) {
    return {
      predictions: [],
      summary: {},
      dominantActivity: null,
      avgConfidence: 0,
      totalSamples: 0,
      activityDetails: [],
      totalDurationSeconds: 0
    };
  }
  
  await initModel();
  
  const predictions = [];
  const summary = {};           // { activity: count }
  const confidenceSum = {};     // { activity: totalConfidence }
  let totalConfidence = 0;
  
  // 批量处理（每批 100 条）
  const batchSize = 100;
  for (let i = 0; i < dataArray.length; i += batchSize) {
    const batch = dataArray.slice(i, i + batchSize);
    
    // 准备批量数据
    const featuresBatch = batch.map(data => normalize([
      data.gyroX_dps || 0,
      data.gyroY_dps || 0,
      data.gyroZ_dps || 0,
      data.accelX_mg || 0,
      data.accelY_mg || 0,
      data.accelZ_mg || 0
    ]));
    
    // 批量预测
    const tensor = tf.tensor2d(featuresBatch);
    const predictions_tensor = model.predict(tensor);
    const probabilitiesBatch = await predictions_tensor.array();
    
    tensor.dispose();
    predictions_tensor.dispose();
    
    // 处理每条结果
    for (let j = 0; j < batch.length; j++) {
      const probs = probabilitiesBatch[j];
      const maxIndex = probs.indexOf(Math.max(...probs));
      const activity = labelMap[maxIndex];
      const conf = probs[maxIndex];
      
      predictions.push({
        index: i + j,
        predictedClass: maxIndex,
        predictedLabel: activity,
        confidence: conf,
        probabilities: probs
      });
      
      totalConfidence += conf;
      summary[activity] = (summary[activity] || 0) + 1;
      confidenceSum[activity] = (confidenceSum[activity] || 0) + conf;
    }
  }
  
  // 计算总时长（传感器时间戳差值 / 5000）
  let minTime = Infinity;
  let maxTime = -Infinity;
  dataArray.forEach(data => {
    const ts = data.timestamp;
    if (ts !== undefined && ts !== null) {
      if (ts < minTime) minTime = ts;
      if (ts > maxTime) maxTime = ts;
    }
  });
  
  // 如果时间戳有效，计算时长；否则使用默认值（每条数据 0.2 秒）
  const totalDurationSeconds = maxTime > minTime 
    ? Math.round((maxTime - minTime) / 5000) 
    : dataArray.length * 0.2;
  
  // 计算每种运动类型的时长和详情
  const activityDetails = Object.entries(summary).map(([activity, count]) => {
    const percentage = (count / dataArray.length) * 100;
    const durationSeconds = Math.round((count / dataArray.length) * totalDurationSeconds);
    const avgConfidence = confidenceSum[activity] / count;
    
    return {
      activity,
      count,
      percentage: parseFloat(percentage.toFixed(1)),
      durationSeconds,
      avgConfidence: parseFloat(avgConfidence.toFixed(4))
    };
  });
  
  // 按数据条数排序
  activityDetails.sort((a, b) => b.count - a.count);
  
  // 找出主要运动类型
  const dominantActivity = activityDetails[0]?.activity || 'sitting';
  
  return {
    predictions,
    summary,
    dominantActivity,
    avgConfidence: totalConfidence / dataArray.length,
    totalSamples: dataArray.length,
    activityDetails,
    totalDurationSeconds,
    activityCounts: activityDetails.map(d => ({
      activity: d.activity,
      count: d.count,
      percentage: d.percentage
    }))
  };
}

/**
 * 计算运动时长
 * @param {Array<Object>} dataArray - 传感器数据数组（需包含 timestamp）
 * @returns {Object} 时长信息
 */
function calculateDuration(dataArray) {
  if (!dataArray || dataArray.length === 0) {
    return { durationSeconds: 0 };
  }
  
  // 计算时长（传感器时间戳差值 / 5000）
  let minTime = Infinity;
  let maxTime = -Infinity;
  
  dataArray.forEach(data => {
    const ts = data.timestamp;
    if (ts !== undefined && ts !== null) {
      if (ts < minTime) minTime = ts;
      if (ts > maxTime) maxTime = ts;
    }
  });
  
  // 时间戳单位：每 5000 单位 = 1 秒
  const durationSeconds = maxTime > minTime 
    ? Math.round((maxTime - minTime) / 5000) 
    : dataArray.length * 0.2;  // 默认每条数据 0.2 秒
  
  return { durationSeconds };
}

/**
 * 检查模型是否已加载
 */
function isModelReady() {
  return model !== null && scalerInfo !== null;
}

/**
 * 获取模型信息
 */
function getModelInfo() {
  return {
    isReady: isModelReady(),
    modelPath: MODEL_PATH,
    scalerPath: SCALER_PATH,
    labelMap: labelMap,
    inputShape: model ? model.inputs[0].shape : null,
    outputShape: model ? model.outputs[0].shape : null
  };
}

module.exports = {
  initModel,
  predict,
  classifyDataset,
  calculateDuration,
  isModelReady,
  getModelInfo
};
