/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ICM45686 9-Axis IMU Sensor
  STM32F103C8T6 ARM Cortex-M3 Microcontroller
	
	Version 1.1.1, 260128 
	
	peripheral_ctrl.h

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
*/

#ifndef PERIPHERAL_CTRL_H_
#define PERIPHERAL_CTRL_H_

void peripheral_reset(void);
void emergency_stop(void);
void peripheral_enter_lowpower(void);
void peripheral_wakeup(void);

#endif /* PERIPHERAL_CTRL_H_ */