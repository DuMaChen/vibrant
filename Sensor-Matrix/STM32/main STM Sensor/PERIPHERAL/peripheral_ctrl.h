#ifndef PERIPHERAL_CTRL_H_
#define PERIPHERAL_CTRL_H_

void peripheral_reset(void);
void emergency_stop(void);
void peripheral_enter_lowpower(void);
void peripheral_wakeup(void);

#endif /* PERIPHERAL_CTRL_H_ */