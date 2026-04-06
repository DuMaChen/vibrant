#include "print.h"
#include <Arduino.h>


// ==================== 线程安全的打印函数====================

// 字符串版本 - 基础实现
void safe_print(const char *str) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.print(str);
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.print(str);
  }
}

// 整数版本
void safe_print(int n) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.print(n); // ✅ 直接调用底层方法
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.print(n); // ✅ 直接调用底层方法
  }
}

void safe_println() {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.println();
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.println();
  }
}

// 字符串版本 - 基础实现
// void safe_println(const char *str) {
//   if (g_print_mutex != NULL) {
//     xSemaphoreTake(g_print_mutex, portMAX_DELAY);
//     Serial.println(str);
//     xSemaphoreGive(g_print_mutex);
//   } else {
//     Serial.println(str);
//   }
// }

void safe_println(int n) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    Serial.println(n);
    xSemaphoreGive(g_print_mutex);
  } else {
    Serial.println(n);
  }
}

/**
 * @brief 线程安全的println函数（格式化版本，带换行）
 * @param format 格式化字符串
 * @param ... 可变参数
 */
void safe_println(const char *format, ...) {
  char buffer[256]; // 缓冲区用于格式化字符串
  va_list args;

  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);

    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.println(buffer);

    xSemaphoreGive(g_print_mutex);
  } else {
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.println(buffer);
  }
}

/**
 * @brief 线程安全的printf函数（支持格式化输出）
 * @param format 格式化字符串
 * @param ... 可变参数
 */
void safe_printf(const char *format, ...) {
  char buffer[256]; // 缓冲区用于格式化字符串
  va_list args;

  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);

    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.print(buffer);

    xSemaphoreGive(g_print_mutex);
  } else {
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Serial.print(buffer);
  }
}