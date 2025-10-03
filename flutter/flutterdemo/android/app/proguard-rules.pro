# 保留 TensorFlow Lite GPU Delegate 类
-keep class org.tensorflow.lite.** { *; }
-dontwarn org.tensorflow.lite.**
-keep class com.google.gson.** { *; }
-keep class io.flutter.plugins.** { *; }
-keep class org.apache.http.** { *; }
-keep class java.net.** { *; }

# 有时 tflite-support 也需要
-keep class org.tensorflow.** { *; }
-dontwarn org.tensorflow.**