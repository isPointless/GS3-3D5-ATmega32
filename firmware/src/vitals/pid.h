/* pid.h - PID controller for one heater. */
#ifndef PID_H
#define PID_H
#include <stdint.h>

void pid_load_gains(void);              /* after any settings change        */
/* Returns the heater on-time in ticks, 0..window. */
uint8_t pid_on_time(uint8_t boiler, uint16_t setpoint, uint16_t measured, uint8_t window);
#endif
