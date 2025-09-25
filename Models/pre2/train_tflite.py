import os
import numpy as np
import pandas as pd
import tensorflow as tf
from tensorflow.keras import layers, models, callbacks
from sklearn.model_selection import train_test_split
from sklearn.preprocessing import StandardScaler


# 配置
DATASET_DIR = "dataset"   # 数据集文件夹（里面是downstairs, walking ...）
OUTPUT_TFLITE = "activity_model.tflite"
OUTPUT_BEST = "best_model.keras"

# 特征列
FEATURE_COLS = [
    "gyroX_raw", "gyroY_raw", "gyroZ_raw",
    "accelX_raw", "accelY_raw", "accelZ_raw",
    "gyroX_dps", "gyroY_dps", "gyroZ_dps",
    "accelX_mg", "accelY_mg", "accelZ_mg",
    "pitch", "roll", "yaw"
]  # 共 15 个


# 数据加载函数
def load_data():
    print("加载数据...")
    class_names = sorted(os.listdir(DATASET_DIR))  # [downstairs, upstairs, walking, ...]
    label_map = {name: idx for idx, name in enumerate(class_names)}

    X, y = [], []
    for class_name in class_names:
        folder = os.path.join(DATASET_DIR, class_name)
        for file in os.listdir(folder):
            if file.endswith(".csv"):
                df = pd.read_csv(os.path.join(folder, file))

                # 过滤，只保留需要的特征列
                if all(col in df.columns for col in FEATURE_COLS):
                    features = df[FEATURE_COLS].values
                    X.append(features)
                    y.extend([label_map[class_name]] * len(features))
                else:
                    print(f"⚠️ {file} 缺少部分特征列，已跳过。")

    X = np.vstack(X).astype(np.float32)
    y = np.array(y)
    print(f"类别映射: {label_map}")
    print(f"总样本数: {len(X)}, 特征维度: {X.shape[1]}")
    return X, y, label_map


# 构建模型
def build_model(input_dim, num_classes):
    model = models.Sequential([
        layers.Dense(256, activation='relu', input_shape=(input_dim,)),
        layers.BatchNormalization(),
        layers.Dropout(0.3),

        layers.Dense(128, activation='relu'),
        layers.BatchNormalization(),
        layers.Dropout(0.3),

        layers.Dense(64, activation='relu'),
        layers.BatchNormalization(),
        layers.Dropout(0.2),

        layers.Dense(num_classes, activation='softmax')
    ])
    model.compile(
        optimizer=tf.keras.optimizers.Adam(learning_rate=1e-3),
        loss='sparse_categorical_crossentropy',
        metrics=['accuracy']
    )
    return model


if __name__ == "__main__":
    X, y, label_map = load_data()

    # 标准化
    scaler = StandardScaler()
    X = scaler.fit_transform(X)

    # 划分训练集和验证集
    X_train, X_val, y_train, y_val = train_test_split(
        X, y, test_size=0.2, random_state=42, stratify=y
    )

    # 构建模型
    model = build_model(input_dim=X.shape[1], num_classes=len(label_map))

    # 回调
    early_stop = callbacks.EarlyStopping(
        monitor='val_loss',
        patience=10,
        restore_best_weights=True
    )

    checkpoint = callbacks.ModelCheckpoint(
        OUTPUT_BEST,
        monitor="val_accuracy",
        save_best_only=True,
        mode="max"
    )

    # 训练
    history = model.fit(
        X_train, y_train,
        validation_data=(X_val, y_val),
        epochs=100,
        batch_size=64,
        callbacks=[early_stop, checkpoint],
        verbose=1
    )

    # 转换为TFLite
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    tflite_model = converter.convert()
    with open(OUTPUT_TFLITE, "wb") as f:
        f.write(tflite_model)
    print(f"已保存 {OUTPUT_TFLITE} 和 {OUTPUT_BEST}")