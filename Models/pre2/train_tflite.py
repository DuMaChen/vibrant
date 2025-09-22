import os
import glob
import pandas as pd
import numpy as np
import tensorflow as tf
from sklearn.model_selection import train_test_split
from sklearn.preprocessing import StandardScaler

# 数据路径
BASE_DIR = os.path.dirname(os.path.abspath(__file__)) #当前文件夹
NEG_DIR = os.path.join(BASE_DIR, "data/sitting/split/negative")
POS_DIR = os.path.join(BASE_DIR, "data/sitting/split/positive")

# 特征列
FEATURE_COLS = [
    "gyroX_raw", "gyroY_raw", "gyroZ_raw",
    "accelX_raw", "accelY_raw", "accelZ_raw",
    "gyroX_dps", "gyroY_dps", "gyroZ_dps",
    "accelX_mg", "accelY_mg", "accelZ_mg"
]

def load_data(folder, label):
    """加载文件夹里的所有CSV文件，返回数据和标签"""
    data_list = []
    for file in glob.glob(os.path.join(folder, "*.csv")):
        df = pd.read_csv(file)
        # 只取需要的特征列
        if all(col in df.columns for col in FEATURE_COLS):
            values = df[FEATURE_COLS].values
            data_list.append(values)
    # 拼接生成标签
    X = np.vstack(data_list)
    y = np.full((X.shape[0],), label)
    return X, y

print("加载负样本数据...")
X_neg, y_neg = load_data(NEG_DIR, 0)
print("加载正样本数据...")
X_pos, y_pos = load_data(POS_DIR, 1)

# 合并
X = np.vstack([X_neg, X_pos])
y = np.concatenate([y_neg, y_pos])

print(f"总样本数: {X.shape[0]}, 特征维度: {X.shape[1]}")


# 数据标准化
scaler = StandardScaler()
X = scaler.fit_transform(X)

# 划分训练集/测试集
X_train, X_test, y_train, y_test = train_test_split(X, y, test_size=0.2, random_state=42)


# 三层全连接神经网络MLP
model = tf.keras.Sequential([
    tf.keras.layers.Input(shape=(X.shape[1],)),
    tf.keras.layers.Dense(64, activation="relu"),
    tf.keras.layers.Dense(32, activation="relu"),
    tf.keras.layers.Dense(1, activation="sigmoid")
])

model.compile(optimizer="adam", loss="binary_crossentropy", metrics=["accuracy"])
model.summary()

# 训练
model.fit(X_train, y_train, epochs=5, batch_size=32, validation_data=(X_test, y_test))   #5个epoch，每批32条数据

# 保存keras模型，后续还能继续加载训练
model.save("sitting_model.keras")

'''继续训练：
# 重新加载模型
model = tf.keras.models.load_model("stepping_model.keras")
# 假设有新数据
# X_new, y_new = ...
# 继续训练（增量训练）
model.fit(X_new, y_new, epochs=5, batch_size=32)
# 训练完成后可以再次保存
model.save("stepping_model_updated.h5")
'''

# 转换为TensorFlow Lite模型
converter = tf.lite.TFLiteConverter.from_keras_model(model)
tflite_model = converter.convert()

with open("sitting_model.tflite", "wb") as f:
    f.write(tflite_model)

print("已保存sitting_model.tflite")
