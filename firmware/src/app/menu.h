/* menu.h - everything behind the FN key.
 *   FN + 2           coffee temperature
 *   FN + steam key   steam temperature       (KEY_STEAM_MENU in config.h)
 *   FN + 4           scale on/off (FN4_SCALE); pre-brewing is in the user menu
 *   FN + power key   switch off              (KEY_POWER in config.h)
 *   FN held 2.5 s    teach mode: pour a drink, stop it, dose is stored
 *     then FN        user menu: clock, automatic on/off, day off, temperatures,
 *                    pre-brewing, service phone, shot timer, counters
 * In standby:
 *   FN held 5 s      technician menu, same order and limits as 1.16
 * In every menu: key 1 down, key 2 up, key 3 save (name, phone: next one),
 * FN save and continue. Clock and on/off times: key 3 also continues.
 * 60 s without a key leaves without saving.
 * FN + 1 is cleaning. Which key does what: buttons.c. Hold times: config.h.                                          */
#ifndef MENU_H
#define MENU_H
#include <stdint.h>
#include "config.h"
#include <stdbool.h>

bool menu_active(void);
bool menu_is_teaching(void);
void menu_reset_fn(void);
void menu_tick(void);
void menu_second(void);
void menu_handle_fn(void);
void menu_open_shortcut(uint8_t key);   /* FN + key */
void menu_open_after_hold(void);        /* FN held  */
void menu_update(void);

#define GAIN_SETS (SEPARATE_PID_GAINS ? 2 : 1)

/* For the display: what is being edited and its value. */
typedef enum {
    EDIT_COFFEE_TEMP, EDIT_STEAM_TEMP, EDIT_PREBREW,
    EDIT_PREBREW_TIMES,                 /* + 0..7: on-time 1-4, off-time 1-4 */
    /* technician menu */
    EDIT_LANGUAGE = EDIT_PREBREW_TIMES + 8,
    EDIT_NAME, EDIT_HEATING, EDIT_TANK, EDIT_TEA_PUMP, EDIT_SENSITIVITY,
    EDIT_SERVICE_CYCLES, EDIT_UNIT,
    EDIT_GAINS,                         /* + 0..2 kP kI kD coffee, 3..5 steam */
    EDIT_PID_BAND = EDIT_GAINS + 3 * GAIN_SETS,
    EDIT_OFFSET, EDIT_FILTER_LITRES,
    /* user menu, behind FN in teach mode; it also passes the first four above */
    EDIT_START,                         /* 3 = open, FN = leave */
    EDIT_CLOCK_HOUR, EDIT_CLOCK_MINUTE, EDIT_CLOCK_DAY, EDIT_CLOCK_FORMAT,
    EDIT_ON_HOUR, EDIT_ON_MINUTE, EDIT_OFF_HOUR, EDIT_OFF_MINUTE, EDIT_CLOSED_DAY,
    EDIT_PHONE, EDIT_SHOT_TIMER,
    EDIT_COUNTERS,                      /* + 0..7, only for reading */
    EDIT_LAST = EDIT_COUNTERS + 7
} edit_item_t;
#define HOUR_NOT_USED  24               /* on/off time: value after 23 */
#define PHONE_SPACE    '/'              /* phone: value before '0' */

bool     menu_is_editing(void);
uint16_t menu_read_item(uint8_t edit_item);             /* for the serial link */
bool     menu_store_item(uint8_t edit_item, uint16_t value);   /* false: out of range */
uint8_t  menu_name_position(void);
uint8_t  menu_edit_item(void);
uint16_t menu_edit_value(void);
#endif
