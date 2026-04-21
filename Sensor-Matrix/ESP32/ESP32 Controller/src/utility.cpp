/*
  ESP32-S3 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-S3 Microcontroller

        Version 2.2.0, 260421

        utility.cpp

  Copyright (c) 2026 Vibrant Motion, the Project. All rights reserved.
*/

#include "utility.h"

int min(int a, int b)
{
    return a < b? a : b;
}
int max(int a, int b)
{
    return a > b ? a : b;
}