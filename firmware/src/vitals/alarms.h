/* alarms.h - one bit per fault, as listed in the manual. */
#ifndef ALARMS_H
#define ALARMS_H
#include <stdint.h>
#include <stdbool.h>

enum {
    ALARM_FLOWMETER      = 0x0001,  /* no flow pulses during a shot         */
    ALARM_COFFEE_HIGH    = 0x0008,  /* coffee temperature probe out of range */
    ALARM_COFFEE_LOW     = 0x0010,
    ALARM_STEAM_HIGH     = 0x0020,  /* steam temperature probe out of range */
    ALARM_STEAM_LOW      = 0x0040,
    ALARM_TANK_EMPTY     = 0x0080,  /* "Refill Tank"                        */
    ALARM_FILL_TIMEOUT   = 0x0100,  /* "Filling-up T-out"                   */
    ALARM_CORRUPT_DATA   = 0x0200,  /* stored settings were invalid         */
    ALARM_FILTER        = 0x0400,  /* "Change Filter": litres reached      */
    ALARM_SERVICE         = 0x0800,  /* "Service": number of shots reached   */
    ALARM_CLOCK_INVALID  = 0x1000,  /* clock chip gave nonsense             */
    ALARM_LEVEL_PROBE    = 0x2000,  /* not seen dry since a boiler drain   */

    ALARM_COFFEE_PROBE   = ALARM_COFFEE_HIGH | ALARM_COFFEE_LOW,
    ALARM_STEAM_PROBE    = ALARM_STEAM_HIGH | ALARM_STEAM_LOW,
    ALARM_NO_WATER       = ALARM_TANK_EMPTY | ALARM_FILL_TIMEOUT
};

extern uint16_t alarms;

static inline void alarm_set(uint16_t mask)    { alarms |= mask; }
static inline void alarm_clear(uint16_t mask)  { alarms &= ~mask; }
static inline bool alarm_active(uint16_t mask) { return (alarms & mask) != 0; }

#endif
