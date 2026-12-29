/* texts.h - every text on the display, in Italian, French and English.
 * Plain ASCII only: the display has no accented letters in this character set. */
#ifndef TEXTS_H
#define TEXTS_H
#include <avr/pgmspace.h>
#include <stdint.h>

enum { LANG_ITALIAN, LANG_FRENCH, LANG_ENGLISH, LANG_COUNT };   /* as in 1.16 */

typedef enum {
    /* normal screens */
    T_STANDBY, T_SHOT, T_HOT_WATER, T_CLEANING, T_TEACH,
    T_TAUGHT, T_TAUGHT_NO_FLOW, T_NOT_STORED,
    T_RESET_DONE, T_SWITCH_OFF_ON, T_READY_IN, T_READY,
    /* faults and reminders */
    T_FILL_TIMEOUT, T_TANK_EMPTY, T_LEVEL_PROBE, T_STEAM_PROBE, T_COFFEE_PROBE, T_NO_FLOW,
    T_SETTINGS_RESET, T_SET_CLOCK, T_CHANGE_FILTER, T_SERVICE_DUE,
    /* boiler drain */
    T_DRAIN, T_RELEASE_KEYS, T_HOT_WATER_IN, T_KEY_CANCELS, T_DRAINING, T_KEY_STOPS,
    T_DRAINED, T_KEY_REFILLS, T_TOO_COLD, T_TO_DRAIN, T_HEAT_BLOCKED,
    /* settings */
    T_SET_COFFEE, T_SET_STEAM, T_PREBREW, T_PREBREW_ON, T_PREBREW_OFF, T_ON, T_OFF,
    T_LANGUAGE, T_NAME, T_HEATING, T_HALF, T_FULL, T_TANK, T_PRESENT, T_ABSENT,
    T_TEA_WATER, T_WITH_PUMP, T_WITHOUT_PUMP, T_SENSITIVITY, T_LOW, T_MID, T_HIGH,
    T_SERVICE_CYCLES, T_UNIT, T_GAINS_COFFEE, T_GAINS_STEAM, T_PID_BAND, T_OFFSET, T_FILTER_LITRES,
    /* user menu */
    T_USER_MENU, T_OPEN_LEAVE, T_CLOCK, T_AUTO_ON, T_AUTO_OFF, T_CLOSED_DAY, T_NO_DAY,
    T_MONDAY, T_TUESDAY, T_WEDNESDAY, T_THURSDAY, T_FRIDAY, T_SATURDAY, T_SUNDAY,
    T_PHONE, T_SHOT_TIMER, T_SHOT_PLAIN,
    T_COUNT_TOTAL, T_COUNT_KEY, T_COUNT_CONTINUOUS, T_COUNT_TEA, T_COUNT_SERVICE,
    /* pre-brewing and language values, as in 1.16 */
    T_DISABLED, T_ENABLED, T_DOSE_1, T_DOSE_2, T_DOSE_3, T_DOSE_4,
    T_LANG_ITALIAN, T_LANG_FRENCH, T_LANG_ENGLISH,
    T_COUNT
} text_id_t;

PGM_P text_get(uint8_t language, text_id_t id);
#endif
