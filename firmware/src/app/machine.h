/* machine.h - power state: start-up, standby, on, and the clock schedule. */
#ifndef MACHINE_H
#define MACHINE_H
#include <stdint.h>
#include <stdbool.h>

typedef enum {              /* numbers are stored in EEPROM, do not change  */
    STATE_STARTING   = 1,
    STATE_PROBE_TEST = 2,   /* keys 4+6 at power-up: shows the readings, any
                             * key = other screen; nothing else runs, until
                             * the power is cut. Not stored                 */
    STATE_RESET_DONE = 3,   /* factory reset finished, waits for power cycle */
    STATE_STANDBY    = 4,
    STATE_FILLING    = 5,   /* on, boiler level not confirmed yet           */
    STATE_READY      = 6    /* on, boiler full, heaters may run             */
} machine_state_t;

/* Who switches on or off, for the serial link. Set just before the call. */
enum { POWER_BY_KEY, POWER_BY_SCHEDULE, POWER_BY_MODULE, POWER_AT_START };
extern uint8_t power_cause;

machine_state_t machine_state(void);
bool machine_is_on(void);
bool machine_probe_test_levels(void);   /* probe test: second screen        */
bool machine_started(void);             /* past start-up: standby or on     */

void machine_power_on(void);
void machine_power_off(void);
void machine_back_to_filling(void);

void machine_tick(void);
void machine_startup(void);             /* start-up keys, load settings     */
void machine_update(void);              /* clock schedule, filling -> ready */
#endif
