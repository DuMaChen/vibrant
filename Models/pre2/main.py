import os
import pandas as pd
import numpy as np
from sklearn.ensemble import RandomForestClassifier
from sklearn.model_selection import train_test_split
from sklearn.metrics import accuracy_score, classification_report, confusion_matrix
import joblib
import tensorflow as tf
import tensorflow_decision_forests as tfdf


def load_and_process_data(positive_dir, negative_dir):
    """
    加载正负样本数据并提取特征
    正样本：原地踏步；负样本：静止
    """
    features_list = []
    labels_list = []
    # 处理正样本（原地踏步）
    for file in os.listdir(positive_dir):
        if file.endswith('.csv'):
            file_path = os.path.join(positive_dir, file)
            try:
                # 跳过#开头的注释行，读取数据
                df = pd.read_csv(file_path, comment='#')
                features = extract_features(df)
                features_list.append(features)
                labels_list.append(1)  # 正样本标签：1（原地踏步）
            except Exception as e:
                print(f"处理正样本 {file_path} 错误: {e}")
    # 处理负样本（静止）
    for file in os.listdir(negative_dir):
        if file.endswith('.csv'):
            file_path = os.path.join(negative_dir, file)
            try:
                df = pd.read_csv(file_path, comment='#')
                features = extract_features(df)
                features_list.append(features)
                labels_list.append(0)  # 负样本标签：0（静止）
            except Exception as e:
                print(f"处理负样本 {file_path} 错误: {e}")
    return np.array(features_list), np.array(labels_list)


def extract_features(df):
    """
    从数据帧中提取特征（仅保留加速度、陀螺仪、时间戳相关）
    输出：单个样本的特征向量（长度84：2个传感器×14列数据×3种统计量）
    """
    features = []
    # 定义需保留的核心数据列（陀螺仪6列+加速度6列+时间戳1列）
    core_cols = [
        # 陀螺仪数据（原始值+物理单位）
        'gyroX_raw', 'gyroY_raw', 'gyroZ_raw',
        'gyroX_dps', 'gyroY_dps', 'gyroZ_dps',
        # 加速度数据（原始值+物理单位）
        'accelX_raw', 'accelY_raw', 'accelZ_raw',
        'accelX_mg', 'accelY_mg', 'accelZ_mg',
        # 时间戳（用于计算采样间隔）
        'timestamp'
    ]

    # 分别处理两个传感器的数据（SensorID=1和SensorID=2）
    for sensor_id in [1, 2]:
        sensor_data = df[df['SensorID'] == sensor_id].copy()  # 复制数据避免警告

        if len(sensor_data) == 0:
            # 若传感器无数据，用0填充（14列×3统计量=42个特征）
            features.extend([0] * 42)
            continue

        # 步骤1：计算时间戳间隔（反映采样规律，运动/静止差异显著）
        sensor_data['time_diff'] = sensor_data['timestamp'].diff().fillna(0)  # 首行差填0
        # 步骤2：筛选有效列（确保数据中存在核心列）
        all_target_cols = core_cols + ['time_diff']  # 加入时间间隔列，共14列
        available_cols = [col for col in all_target_cols if col in sensor_data.columns]
        sensor_data_filtered = sensor_data[available_cols]

        # 步骤3：计算统计特征（均值→稳定性，标准差→波动，范围→极值差异）
        means = sensor_data_filtered.mean().values  # 均值：数据中心趋势
        stds = sensor_data_filtered.std().values  # 标准差：数据波动程度
        ranges = (sensor_data_filtered.max() - sensor_data_filtered.min()).values  # 范围：数据跨度

        # 步骤4：合并单个传感器的特征（14列×3统计量=42个特征）
        sensor_features = np.concatenate([means, stds, ranges])
        features.extend(sensor_features)

    return features


def train_random_forest(X, y):
    """
    训练随机森林二分类模型（原地踏步/静止）
    返回：训练好的模型、训练集/测试集
    """
    # 划分训练集（90%）和测试集（10%）， stratify=y确保类别分布一致
    X_train, X_test, y_train, y_test = train_test_split(
        X, y, test_size=0.1, random_state=42, stratify=y
    )

    # 初始化随机森林（class_weight='balanced'处理类别不平衡）
    rf = RandomForestClassifier(
        n_estimators=100,  # 100棵决策树
        max_depth=10,  # 限制树深防止过拟合
        random_state=42,  # 固定随机种子确保可复现
        class_weight='balanced'  # 平衡正负样本权重
    )
    rf.fit(X_train, y_train)

    # 模型评估
    y_pred = rf.predict(X_test)
    accuracy = accuracy_score(y_test, y_pred)
    print(f"模型准确率: {accuracy:.4f}")
    print("\n分类报告（精确率/召回率/F1值）:")
    print(classification_report(y_test, y_pred, target_names=['静止(0)', '原地踏步(1)']))
    print("\n混淆矩阵（行：真实标签，列：预测标签）:")
    print(confusion_matrix(y_test, y_pred))

    return rf, X_train, X_test, y_train, y_test


def convert_to_tflite(rf_model, output_path):
    """
    将随机森林模型转换为TensorFlow Lite格式（用于边缘设备推理）
    """
    # 用Keras包装随机森林（TF Lite需兼容Keras模型结构）
    input_shape = (rf_model.n_features_in_,)  # 输入维度：特征向量长度（84）
    model = tf.keras.Sequential([
        tf.keras.layers.InputLayer(input_shape=input_shape),
        tf.keras.layers.Lambda(
            # 调用随机森林的预测概率（仅返回正类概率，用于二分类判断）
            lambda x: tf.py_function(
                func=lambda inp: rf_model.predict_proba(inp.numpy())[:, 1:],  # [:,1:]取正类概率
                inp=[x],
                Tout=tf.float32
            ),
            output_shape=(1,)  # 输出：1个概率值（0~1，越大概率越倾向于原地踏步）
        )
    ])

    # 转换为TFLite格式
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    tflite_model = converter.convert()

    # 保存模型
    with open(output_path, 'wb') as f:
        f.write(tflite_model)
    print(f"\nTFLite模型已保存到: {output_path}")


def main():
    # 1. 设置数据路径（需确保正负样本文件夹存在）
    positive_dir = "stepping/splitted/positive"  # 原地踏步样本路径
    negative_dir = "stepping/splitted/negative"  # 静止样本路径

    # 2. 加载并处理数据
    print("正在加载和处理数据...")
    X, y = load_and_process_data(positive_dir, negative_dir)
    print(f"数据集信息: 样本数={X.shape[0]}, 特征数={X.shape[1]}, 标签数={y.shape[0]}")
    print(f"正负样本分布: 原地踏步(1)={np.sum(y)}, 静止(0)={len(y) - np.sum(y)}")

    # 3. 训练随机森林模型
    print("\n开始训练随机森林模型...")
    # 假设X_train, y_train是你的训练数据（DataFrame格式）
    train_ds = tfdf.keras.pd_dataframe_to_tf_dataset(pd.concat([X_train, y_train], axis=1), label="标签列名")

    # 训练随机森林模型
    model = tfdf.keras.RandomForestModel()
    model.fit(train_ds)

    # 评估模型
    test_ds = tfdf.keras.pd_dataframe_to_tf_dataset(pd.concat([X_test, y_test], axis=1), label="标签列名")
    model.evaluate(test_ds)

    # 转换为TFLite
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    tflite_model = converter.convert()

    # 保存模型
    with open("stepping_detection.tflite", "wb") as f:
        f.write(tflite_model)

    # 6. 保存模型元信息（推理时需匹配特征维度）
    with open("model_info.txt", "w") as f:
        f.write(f"feature_dim:{X.shape[1]}\n")  # 特征维度（固定为84）
        f.write(f"classes:0,1\n")  # 类别：0=静止，1=原地踏步
        f.write(f"positive_class:1（原地踏步）\n")
        f.write(f"negative_class:0（静止）\n")
        f.write(f"input_features:2个传感器×14列数据（6陀螺仪+6加速度+1时间戳+1时间间隔）×3统计量")

    print("\n训练流程完成！输出文件：")
    print("1. stepping_detection_rf.model: 原始随机森林模型")
    print("2. stepping_detection.tflite: TFLite轻量化模型")
    print("3. model_info.txt: 模型元信息（特征维度/类别说明）")


if __name__ == "__main__":
    main()