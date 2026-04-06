#ifndef PRINT_H_
#define PRINT_H_

#include <Arduino.h>
#include "freertos/task.h"

extern SemaphoreHandle_t g_print_mutex;

void safe_print(const char *str);
void safe_print(int n);
void safe_println();
void safe_println(int n);
// void safe_println(const char *str);
void safe_println(const char *format, ...);
void safe_printf(const char *format, ...);

#endif // PRINT_H_