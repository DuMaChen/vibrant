# 保留 TensorFlow Lite GPU Delegate 类
-keep class org.tensorflow.lite.** { *; }
-dontwarn org.tensorflow.lite.**

# 有时 tflite-support 也需要
-keep class org.tensorflow.** { *; }
-dontwarn org.tensorflow.**