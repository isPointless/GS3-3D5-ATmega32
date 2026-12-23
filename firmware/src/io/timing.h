/* timing.h - 1 ms heartbeat, 100 ms ticks, and the flowmeter pulse input. */
#ifndef TIMING_H
#define TIMING_H
#include <stdint.h>
#include <stdbool.h>

#define SECONDS(s) ((uint16_t)((s) * 10))     /* timers count 0.1 s ticks */

void timing_init(void);
uint16_t millis(void);
bool timing_tick_due(void);      /* true once per 0.1 s                    */
bool timing_second_due(void);    /* call once per tick; true each 10th     */

/* Count a timer down to zero and leave it there. */
#define COUNT_DOWN(t) do { if (t) (t)--; } while (0)

extern uint8_t blink_fast;       /* 5..0, 0.6 s period  */
extern uint8_t blink_slow;       /* 10..0, 1.1 s period */
void timing_blink_tick(void);
#endif
