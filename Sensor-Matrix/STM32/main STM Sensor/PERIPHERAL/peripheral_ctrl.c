/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.1, 260128 
	
	peripheral_ctrl.c

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#include "ICM45686.h"
#include "Si24R1.h"
#include "main.h"
#include "spi.h"
#include "stm32f10x.h"
#include "usart.h"

extern uint8_t local_unicast_addr[5];
extern const uint8_t RX_ADDRESS[5]; // 引用Si24R1中的广播地址




// 外设复位（高优先级，复用初始化逻辑）
void peripheral_reset(void) {
  // 1. 先关闭所有外设，避免复位冲突
  SI24R1_EnterPowerDown();  // Si24R1进入掉电模式
  ICM45686_EnterShutdown(); // ICM45686进入关闭模式

  // 2. 复用main.c中的初始化逻辑，重新初始化所有外设
  GPIO_Configuration(); // 复用GPIO配置
  SPI1_Init();          // 复用SPI1初始化（Si24R1用）
  SPI2_Init();          // 复用SPI2初始化（ICM45686用）

  // 3. 重新初始化Si24R1
  if (SI24R1_Check() == 0) { // 检查Si24R1是否存在
    SI24R1_Config();         // 复用配置函数
    SI24R1_RX_Mode();        // 进入接收模式
		// SI24R1_EnableDualAddressListening(local_unicast_addr, RX_ADDRESS);
  }

  // 4. 重新初始化ICM45686
  initialize(); // 复用main.c中的ICM初始化函数

  printf("Peripherals reset completed\r\n");
}

// 紧急停止：立即关闭所有外设
void emergency_stop(void) {
  // 1. Si24R1强制掉电（最高优先级关闭）
  // SI24R1_EnterPowerDown();

  // 2. ICM45686进入深度关闭模式
  ICM45686_EnterShutdown();

  // 3. 禁用SPI外设时钟，进一步降低功耗
  // RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, DISABLE);
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, DISABLE);

  printf("Emergency stop: all peripherals closed\r\n");
}

// 停止信号：外设置低功耗模式
void peripheral_enter_lowpower(void) {
  // 1. Si24R1保持接收模式（最低功耗的活跃状态）
  SI24R1_RX_Mode();

  // 2. ICM45686切换到低功耗模式（保留基础功能）
  ICM45686_EnterLowPower();

  printf("Peripherals entered low-power mode\r\n");
}

// 唤醒：从低功耗模式恢复正常工作
void peripheral_wakeup(void) {
  // 1. 重新使能SPI时钟
  //RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, ENABLE);
  RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);

  // 2. ICM45686从低功耗切换到正常模式
  ICM45686_EnterNormalMode();

  // 3. Si24R1保持接收模式（无需额外操作）
  printf("Peripherals woken up\r\n");
}