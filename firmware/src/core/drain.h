/* drain.h - empties part of the steam boiler through the hot water valve.
 *
 * Standby only: hold FN + KEY_DRAIN (DRAIN_HOLD), release, then a short countdown.
 * Any key cancels or stops. The pump never runs and the boiler never fills.
 *
 * Level probe lock: a drained boiler with a probe stuck on "water" would be
 * heated dry. So opening the valve blocks both heaters until the probe has
 * read "dry" once. The lock is stored and survives a power cut.             */
#ifndef DRAIN_H
#define DRAIN_H
#include <stdint.h>
#include <stdbool.h>
#include "config.h"

typedef enum {
    DRAIN_IDLE,
    DRAIN_RELEASE,          /* waiting until all keys are released */
    DRAIN_COUNTDOWN,
    DRAIN_OPEN,             /* valve open */
    DRAIN_TOO_COLD,         /* message for 10 s */
    DRAIN_ENDED,            /* message until the machine is switched on */
    DRAIN_PROBE_BAD
} drain_phase_t;

#if BOILER_DRAIN
void drain_startup(bool clear_lock);    /* load the lock; keys 2+5 clear it */
void drain_tick(void);                  /* every 0.1 s */
void drain_update(void);                /* before the menus: takes the keys */
drain_phase_t drain_phase(void);
bool drain_active(void);                /* from key release to valve closed */
uint8_t drain_seconds_left(void);
#else
static inline void drain_startup(bool clear_lock) { (void)clear_lock; }
static inline void drain_tick(void) { }
static inline void drain_update(void) { }
static inline drain_phase_t drain_phase(void) { return DRAIN_IDLE; }
static inline bool drain_active(void) { return false; }
static inline uint8_t drain_seconds_left(void) { return 0; }
#endif
#endif
