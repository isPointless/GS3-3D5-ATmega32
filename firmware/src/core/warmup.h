/* warmup.h - display only: how long until the machine is warmed through.
 *
 * Switched on cold: when the coffee boiler reaches its temperature a timer of
 * WARMUP_TIMER_S counts down on the lower line, then it says READY. Any key
 * removes it, and still does its own job. It never influences heating or
 * drinks. Switched on with a coffee boiler of WARMUP_COLD or more: no timer. */
#ifndef WARMUP_H
#define WARMUP_H
#include <stdint.h>
#include <stdbool.h>
void     warmup_start(void);            /* machine switched on  */
void     warmup_stop(void);             /* machine switched off */
void     warmup_second(void);
void     warmup_update(void);           /* right after the keys are read */
bool     warmup_shown(void);
uint16_t warmup_seconds_left(void);     /* 0 = ready */
#endif
