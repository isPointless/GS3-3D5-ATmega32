/* flow.c - see flow.h. Shared with the interrupt, so access is atomic. */
#include <util/atomic.h>
#include "io/flow.h"

static volatile uint16_t target;
static volatile uint16_t total;
static volatile uint8_t watchdog;
static volatile uint16_t all_pulses;     /* since power-up, wraps */

void flow_sample(bool level)
{
    static bool previous;
    if (level && !previous) {
        if (target) {
            target--;
            watchdog = FLOW_WATCHDOG_TICKS;
        }
        total++;
        all_pulses++;
    }
    previous = level;
}

void flow_tick(void)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { if (watchdog) watchdog--; }
}

void flow_set_target(uint16_t pulses)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { target = pulses; }
}

uint16_t flow_target(void)
{
    uint16_t t;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { t = target; }
    return t;
}

uint16_t flow_pulses(void)
{
    uint16_t n;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { n = all_pulses; }
    return n;
}

void flow_watchdog_restart(void) { watchdog = FLOW_WATCHDOG_TICKS; }
uint8_t flow_watchdog(void)      { return watchdog; }

void flow_add_estimate(uint8_t pulses)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { total += pulses; }
}

uint16_t flow_take_total(void)
{
    uint16_t t;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { t = total; total = 0; }
    return t;
}
