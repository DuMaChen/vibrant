#include "print.h"
#include <stdio.h>
#include <stdarg.h>

// 字符串版本 - 基础实现
void safe_print(const char *str) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    printf("%s", str);
    xSemaphoreGive(g_print_mutex);
  } else {
    printf("%s", str);
  }
}

// 整数版本
void safe_print(int n) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    printf("%d", n);
    xSemaphoreGive(g_print_mutex);
  } else {
    printf("%d", n);
  }
}

void safe_println() {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    printf("\n");
    xSemaphoreGive(g_print_mutex);
  } else {
    printf("\n");
  }
}

void safe_println(int n) {
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    printf("%d\n", n);
    xSemaphoreGive(g_print_mutex);
  } else {
    printf("%d\n", n);
  }
}

void safe_println(const char *format, ...) {
  va_list args;
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    xSemaphoreGive(g_print_mutex);
  } else {
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
  }
}

void safe_printf(const char *format, ...) {
  va_list args;
  if (g_print_mutex != NULL) {
    xSemaphoreTake(g_print_mutex, portMAX_DELAY);
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    xSemaphoreGive(g_print_mutex);
  } else {
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
  }
}