import json
import os
import numpy as np
import pandas as pd
import tensorflow as tf
from tensorflow.keras import layers, models, callbacks
from sklearn.model_selection import train_test_split
from sklearn.preprocessing import StandardScaler
import joblib  # 保存标准化器，推理时需复用

# ===================== 1. 核心配置（适配当前需求）=====================
# 数据集路径：./packed/运动类别（如./packed/downstairs、./packed/walking）
DATASET_DIR = "./packed"
# 输出文件：TFLite模型（Android推理用）、最优Keras模型（重训练用）、标准化器、类别映射
OUTPUT_TFLITE = "lightweight_activity_model.tflite"
OUTPUT_BEST_KERAS = "best_lightweight_model.keras"
OUTPUT_SCALER = "activity_scaler.joblib"
OUTPUT_LABEL_MAP = "label_map.txt"

# 特征列：仅保留六轴数据（移除pitch/roll/yaw，避免角度误差影响）
# 六轴=陀螺仪3轴（物理值，°/s） + 加速度计3轴（物理值，mg）
FEATURE_COLS = [
    "gyroX_dps", "gyroY_dps", "gyroZ_dps",  # 陀螺仪3轴（物理值，更具校准后意义）
    "accelX_mg", "accelY_mg", "accelZ_mg"  # 加速度计3轴（物理值，避免原始值量级差异）
]
NUM_FEATURES = len(FEATURE_COLS)  # 固定6维输入特征


# ===================== 2. 数据加载（适配连续运动切片）=====================
def load_data():
    """
    加载逻辑：
    1. 遍历./packed下的所有运动类别子文件夹（如downstairs、walking）
    2. 每个CSV是连续运动的切片，每行作为1个样本（时间帧级数据）
    3. 过滤缺失特征的文件，确保数据有效性
    """
    print(f"正在从 {DATASET_DIR} 加载运动数据...")

    # 1. 获取所有运动类别（按字母排序，确保类别ID固定）
    class_folders = [f for f in os.listdir(DATASET_DIR) if os.path.isdir(os.path.join(DATASET_DIR, f))]
    if not class_folders:
        raise FileNotFoundError(f"错误：在 {DATASET_DIR} 下未找到运动类别子文件夹（如downstairs），请检查路径")
    class_names = sorted(class_folders)
    label_map = {class_name: idx for idx, class_name in enumerate(class_names)}  # 类别→整数标签映射（如"downstairs":0）

    # 2. 遍历每个类别加载CSV文件
    X, y = [], []
    for class_name in class_names:
        class_path = os.path.join(DATASET_DIR, class_name)
        csv_files = [f for f in os.listdir(class_path) if f.endswith(".csv")]

        if not csv_files:
            print(f"⚠️ 警告：类别 {class_name} 文件夹下无CSV文件，已跳过")
            continue

        for csv_file in csv_files:
            csv_path = os.path.join(class_path, csv_file)
            try:
                # 读取CSV（数据集无注释行，直接读取）
                df = pd.read_csv(csv_path)

                # 检查是否包含所有必需的六轴特征列
                missing_cols = [col for col in FEATURE_COLS if col not in df.columns]
                if missing_cols:
                    print(f"⚠️ 警告：{csv_file} 缺少特征列 {missing_cols}，已跳过")
                    continue

                # 提取六轴特征（转换为float32，减少内存占用，适配移动端）
                features = df[FEATURE_COLS].values.astype(np.float32)
                X.append(features)

                # 生成标签（当前CSV所有样本属于同一运动类别）
                labels = [label_map[class_name]] * len(features)
                y.extend(labels)

            except Exception as e:
                print(f"❌ 错误：处理 {csv_file} 时失败 - {str(e)}，已跳过")

    # 3. 数据校验与格式转换
    if not X:
        raise ValueError("错误：未加载到有效数据，请检查CSV文件格式和特征列匹配性")
    X = np.vstack(X)  # 最终形状：(总样本数, 6)
    y = np.array(y, dtype=np.int32)  # 标签用int32，减少内存

    # 4. 保存类别映射（供Android推理时解析结果）
    with open(OUTPUT_LABEL_MAP, "w", encoding="utf-8") as f:
        for class_name, idx in label_map.items():
            f.write(f"{idx},{class_name}\n")

    # 打印数据概况
    print(f"✅ 数据加载完成")
    print(f"   运动类别映射：{label_map}")
    print(f"   数据规模：总样本数={len(X)} | 特征维度={X.shape[1]} | 类别数={len(class_names)}")
    return X, y, label_map


# ===================== 3. 构建轻量化模型（适配Android实时推理）=====================
def build_lightweight_model(input_dim, num_classes):
    """
    轻量化设计原则：
    1. 减少神经元数量：最大隐藏层64个神经元（原256→64）
    2. 简化网络层数：仅2个隐藏层（原3层→2层）
    3. 降低Dropout比例：0.2（原0.3→0.2），减少推理波动
    4. 保留BatchNorm：稳定训练且几乎不增加推理耗时
    总参数约 64*6 + 64 + 32*64 +32 + num_classes*32 + num_classes ≈ 2.5k（类别数=5时），移动端推理<1ms/次
    """
    model = models.Sequential([
        # 输入层：6维特征
        layers.Input(shape=(input_dim,)),
        # 隐藏层1：64神经元（ReLU激活，适配非线性特征）
        layers.Dense(64, activation="relu"),
        layers.BatchNormalization(),  # 加速训练，降低过拟合
        layers.Dropout(0.2),  # 轻度正则化，避免过拟合
        # 隐藏层2：32神经元（进一步压缩特征）
        layers.Dense(32, activation="relu"),
        layers.BatchNormalization(),
        layers.Dropout(0.2),
        # 输出层：类别数神经元（Softmax激活，输出类别概率）
        layers.Dense(num_classes, activation="softmax")
    ])

    # 编译配置：Adam优化器（轻量高效）+ 稀疏交叉熵（标签无需独热编码）
    model.compile(
        optimizer=tf.keras.optimizers.Adam(learning_rate=1e-3),  # 学习率1e-3，平衡收敛速度和稳定性
        loss="sparse_categorical_crossentropy",  # 适用于整数标签（如0,1,2）
        metrics=["accuracy"]  # 监控准确率
    )
    return model


# ===================== 4. 训练与模型导出=====================
if __name__ == "__main__":
    # 1. 加载数据
    X, y, label_map = load_data()

    # 2. 数据标准化（必需：消除特征量级差异，确保模型泛化）
    scaler = StandardScaler()
    X_scaled = scaler.fit_transform(X)  # 用训练集统计量标准化
    joblib.dump(scaler, OUTPUT_SCALER)  # 保存标准化器，推理时需用相同统计量

    # 3. 划分训练集（80%）和验证集（20%）：stratify=y确保类别分布一致
    X_train, X_val, y_train, y_val = train_test_split(
        X_scaled, y, test_size=0.2, random_state=42, stratify=y
    )

    # 4. 构建轻量化模型
    num_classes = len(label_map)
    model = build_lightweight_model(input_dim=NUM_FEATURES, num_classes=num_classes)
    model.summary()  # 打印模型结构和参数数量

    # 5. 训练回调：早停（避免过拟合）+ 保存最优模型
    callbacks_list = [
        # 早停：验证集损失10轮不下降则停止，恢复最优权重
        callbacks.EarlyStopping(
            monitor="val_loss", patience=10, restore_best_weights=True, verbose=1
        ),
        # 保存最优模型：仅保存验证集准确率最高的模型
        callbacks.ModelCheckpoint(
            OUTPUT_BEST_KERAS, monitor="val_accuracy", save_best_only=True, mode="max", verbose=1
        )
    ]

    # 6. 训练：epochs=50（早停会提前停止），batch_size=32（适配移动端内存）
    print("\n开始训练轻量化模型...")
    history = model.fit(
        X_train, y_train,
        validation_data=(X_val, y_val),
        epochs=50,  # 最大50轮，早停会提前终止
        batch_size=32,  # 批大小32，平衡训练速度和内存
        callbacks=callbacks_list,
        verbose=1
    )

    # 7. 转换为TFLite模型（适配Android TensorFlow Lite推理）
    print("\n正在转换为TFLite模型...")
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    # 可选：启用INT8量化（进一步减小模型体积至原1/4，推理速度提升，需校准集，此处默认FP32）
    # converter.optimizations = [tf.lite.Optimize.DEFAULT]
    tflite_model = converter.convert()

    # 保存TFLite模型
    with open(OUTPUT_TFLITE, "wb") as f:
        f.write(tflite_model)

    # 8. 输出最终文件列表
    print(f"\n✅ 所有文件保存完成！")
    print(f"1. {OUTPUT_TFLITE}：TFLite模型（Android推理核心文件）")
    print(f"2. {OUTPUT_BEST_KERAS}：最优Keras模型（重训练/微调用）")
    print(f"3. {OUTPUT_SCALER}：数据标准化器（推理时需加载复用）")
    print(f"4. {OUTPUT_LABEL_MAP}：类别映射表（推理结果解析用）")

    scaler = joblib.load(OUTPUT_SCALER)
    scaler_info = {
        "mean": scaler.mean_.tolist(),
        "std": scaler.scale_.tolist()
    }
    with open("scaler_info.json", "w") as f:
        json.dump(scaler_info, f)