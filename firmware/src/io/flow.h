/* flow.h - flowmeter pulses: dose countdown, no-flow watchdog, water total. */
#ifndef FLOW_H
#define FLOW_H
#include <stdint.h>
#include <stdbool.h>

void flow_sample(bool level);             /* called every 1 ms (interrupt)  */
void flow_tick(void);                     /* every 0.1 s                    */

void flow_set_target(uint16_t pulses);    /* pulses left in this shot       */
uint16_t flow_target(void);

void flow_watchdog_restart(void);
uint8_t flow_watchdog(void);              /* 60 = pulse just seen, 0 = none for 6 s */
#define FLOW_WATCHDOG_TICKS 60

void flow_add_estimate(uint8_t pulses);   /* tea water bypasses the meter   */
uint16_t flow_take_total(void);           /* pulses since last call         */
uint16_t flow_pulses(void);               /* since power-up, wraps          */
#endif
