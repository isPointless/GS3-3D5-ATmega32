/* menu.c - see menu.h. */
#include "config.h"
#include "app/menu.h"
#include "vitals/alarms.h"
#include "core/brew.h"
#include "core/drain.h"
#include "io/keypad.h"
#include "app/machine.h"
#include "io/outputs.h"
#include "io/rtc.h"
#include "core/settings.h"
#include "core/tea.h"
#include "io/timing.h"
#include "vitals/pid.h"
#include "core/scale.h"
#include "rs232/link.h"

#define MENU_TIMEOUT    SECONDS(60)
#define TEACH_WAIT_S    30
#define REPEAT_DELAY    8               /* 0.8 s before a held key repeats */

#define KEY_DOWN  1
#define KEY_UP    2
#define KEY_ENTER 3

typedef enum { MENU_NONE, MENU_TEACH, MENU_EDIT } menu_t;

static menu_t   menu;
static bool     leave_requested;
static bool     fn_armed;               /* FN pressed, hold not yet used */
static uint16_t timeout;
static uint8_t  teach_seconds;
static uint8_t  repeat_up, repeat_down;

static uint8_t  item;                   /* edit_item_t */
static uint16_t value;
static uint8_t  name_position;          /* also for the phone number */
static bool     user_menu;              /* opened from teach mode */

bool     menu_active(void)      { return menu != MENU_NONE; }
bool     menu_is_teaching(void) { return menu == MENU_TEACH; }
bool     menu_is_editing(void)  { return menu == MENU_EDIT; }
uint8_t  menu_edit_item(void)   { return item; }
uint16_t menu_edit_value(void)  { return value; }
uint8_t  menu_name_position(void) { return name_position; }

void menu_reset_fn(void) { fn_timer = 0; fn_armed = false; }

void menu_tick(void)
{
    COUNT_DOWN(timeout);
    COUNT_DOWN(repeat_up);
    COUNT_DOWN(repeat_down);
}
void menu_second(void) { COUNT_DOWN(teach_seconds); }

/* ---- Editing one value ------------------------------------------------- */

typedef struct { uint16_t min, max; uint8_t step; bool repeats, wraps; } range_t;

static range_t item_range(void)
{
    const limits_t *limit = settings_limits();
    bool    f    = settings.fahrenheit;
    uint8_t step = f ? 3 : 2;                             /* 0.2 C or 0.3 F */
    switch (item) {
    case EDIT_COFFEE_TEMP:    return (range_t){ limit->coffee_min, limit->coffee_max, step, true, true };
    case EDIT_STEAM_TEMP:     return (range_t){ limit->steam_min,  limit->steam_max,  step, true, true };
    case EDIT_LANGUAGE:       return (range_t){ 0, 2, 1, false, true };
    case EDIT_NAME:           return (range_t){ ' ', 'Z', 1, true, true };
    case EDIT_SENSITIVITY:    return (range_t){ PROBE_LOW, PROBE_HIGH, 1, false, false };
    case EDIT_PREBREW:
    case EDIT_HEATING:
    case EDIT_TANK:
    case EDIT_TEA_PUMP:
    case EDIT_UNIT:           return (range_t){ 0, 1, 1, false, false };
    case EDIT_SERVICE_CYCLES: return (range_t){ 0, 250, 1, true, false };          /* x 100 */
    case EDIT_PID_BAND:       return (range_t){ f ? 36 : 20, limit->band_max, step, true, false };
    case EDIT_OFFSET:         return (range_t){ 0, f ? 360 : 200, step, true, false }; /* middle = 0 */
    case EDIT_FILTER_LITRES:  return (range_t){ 0, 9999, 1, true, false };
    case EDIT_CLOCK_HOUR:     return (range_t){ 0, 23, 1, true, true };
    case EDIT_CLOCK_MINUTE:
    case EDIT_ON_MINUTE:
    case EDIT_OFF_MINUTE:     return (range_t){ 0, 59, 1, true, true };
    case EDIT_CLOCK_DAY:      return (range_t){ 1, 7, 1, false, true };
    case EDIT_ON_HOUR:
    case EDIT_OFF_HOUR:       return (range_t){ 0, HOUR_NOT_USED, 1, true, true };
    case EDIT_CLOSED_DAY:     return (range_t){ 0, 7, 1, false, true };
    case EDIT_CLOCK_FORMAT:   return (range_t){ 0, 1, 1, false, true };
    case EDIT_SHOT_TIMER:     return (range_t){ 0, 1, 1, false, false };
    case EDIT_PHONE:          return (range_t){ PHONE_SPACE, '9', 1, true, true };
    }
    if (item == EDIT_START || item >= EDIT_COUNTERS) return (range_t){ 0, 0, 1, false, false };
    if (item >= EDIT_GAINS)   return (range_t){ 0, 999, 1, true, true };
    return (range_t){ 0, 50, 1, true, true };             /* pre-brew times */
}

/* Where a setting is stored. One of the two pointers is set. */
typedef struct { uint8_t *byte; uint16_t *word; } place_t;

static place_t item_place(void)
{
    switch (item) {
    case EDIT_COFFEE_TEMP:    return (place_t){ .word = &settings.setpoint[COFFEE] };
    case EDIT_STEAM_TEMP:     return (place_t){ .word = &settings.setpoint[STEAM] };
    case EDIT_PREBREW:        return (place_t){ .byte = &settings.prebrew };
    case EDIT_LANGUAGE:       return (place_t){ .byte = &settings.language };
    case EDIT_NAME:           return (place_t){ .byte = (uint8_t *)&settings.name[name_position] };
    case EDIT_HEATING:        return (place_t){ .byte = &settings.one_heater_at_a_time };
    case EDIT_TANK:           return (place_t){ .byte = &settings.tank_present };
    case EDIT_TEA_PUMP:       return (place_t){ .byte = &settings.tea_with_pump };
    case EDIT_SENSITIVITY:    return (place_t){ .byte = &settings.probe_sensitivity };
    case EDIT_SERVICE_CYCLES: return (place_t){ .byte = &settings.service_shots_x100 };
    case EDIT_UNIT:           return (place_t){ .byte = &settings.fahrenheit };
    case EDIT_PID_BAND:       return (place_t){ .word = &settings.pid_band };
    case EDIT_OFFSET:         return (place_t){ .word = &settings.coffee_display_offset };
    case EDIT_FILTER_LITRES:  return (place_t){ .word = &settings.filter_litres };
    case EDIT_CLOCK_FORMAT:   return (place_t){ .byte = &settings.clock_format };
    case EDIT_ON_HOUR:        return (place_t){ .byte = &schedule.on_hour };
    case EDIT_ON_MINUTE:      return (place_t){ .byte = &schedule.on_minute };
    case EDIT_OFF_HOUR:       return (place_t){ .byte = &schedule.off_hour };
    case EDIT_OFF_MINUTE:     return (place_t){ .byte = &schedule.off_minute };
    case EDIT_CLOSED_DAY:     return (place_t){ .byte = &schedule.closed_day };
    case EDIT_PHONE:          return (place_t){ .byte = (uint8_t *)&settings.phone[name_position] };
    case EDIT_SHOT_TIMER:     return (place_t){ .byte = &settings.show_shot_timer };
    }
    if (item >= EDIT_GAINS) {
        uint8_t i = item - EDIT_GAINS, boiler = i / 3;
        uint16_t *gain[3] = { settings.kp, settings.ki, settings.kd };
        return (place_t){ .word = &gain[i % 3][boiler] };
    }
    uint8_t i = item - EDIT_PREBREW_TIMES;
    return (place_t){ .byte = i < 4 ? &settings.prebrew_on[i] : &settings.prebrew_off[i - 4] };
}

/* Items that are not simply a stored number. */
static bool no_place(void) { return item == EDIT_START || item >= EDIT_COUNTERS; }

static void item_load(void)
{
    if (no_place())                  { value = 0; return; }
    if (item == EDIT_CLOCK_HOUR)     { value = clock_now.hour;    return; }
    if (item == EDIT_CLOCK_MINUTE)   { value = clock_now.minute;  return; }
    if (item == EDIT_CLOCK_DAY)      { value = clock_now.weekday; return; }

    place_t place = item_place();
    value = place.word ? *place.word : *place.byte;
    if ((item == EDIT_ON_HOUR || item == EDIT_OFF_HOUR) && value > 23) value = HOUR_NOT_USED;
    if ((item == EDIT_CLOCK_FORMAT || item == EDIT_SHOT_TIMER) && value > 1) value = 0;
    if (item == EDIT_PHONE && value < '0') value = PHONE_SPACE;
}

static void save_clock(void)
{
    rtc_set(item == EDIT_CLOCK_HOUR   ? value : clock_now.hour,
            item == EDIT_CLOCK_MINUTE ? value : clock_now.minute,
            item == EDIT_CLOCK_DAY    ? value : clock_now.weekday);
}

/* Hour and minute are switched on and off together. */
static void save_schedule_hour(uint8_t *time)           /* hour, then minute */
{
    if (value == HOUR_NOT_USED) time[0] = time[1] = TIME_DISABLED;
    else {
        time[0] = value;
        if (time[1] > 59) time[1] = 0;
    }
    settings_save_field(time, 2);
}

static void item_save(void)
{
    if (no_place()) return;
    if (item == EDIT_UNIT) { settings_change_unit(value); return; }
    if (item >= EDIT_CLOCK_HOUR && item <= EDIT_CLOCK_DAY) { save_clock(); return; }
    if (item == EDIT_ON_HOUR)  { save_schedule_hour(&schedule.on_hour);  return; }
    if (item == EDIT_OFF_HOUR) { save_schedule_hour(&schedule.off_hour); return; }
    if (item == EDIT_PHONE && value == PHONE_SPACE) value = ' ';

    place_t place = item_place();
    if (place.word) {
        *place.word = value;
        settings_save_field(place.word, sizeof(uint16_t));
    } else {
        *place.byte = value;
        settings_save_field(place.byte, 1);
    }
    if (item >= EDIT_GAINS && item < EDIT_PID_BAND) {
        if (!SEPARATE_PID_GAINS) {                        /* as 1.16: same for both */
            place.word[STEAM] = value;
            settings_save_field(&place.word[STEAM], sizeof(uint16_t));
        }
        pid_load_gains();
    }
}

static bool time_used(uint8_t hour) { return hour <= 23; }

/* The user menu runs through the clock items, then the temperatures and
 * pre-brewing (shared with FN + 2 / 4), then the phone, timer and counters. */
static void item_next(void)
{
    bool prebrew_done = (item == EDIT_PREBREW && !settings.prebrew)
                     || (item == EDIT_PREBREW_TIMES + 7);
    bool last = item == EDIT_LAST || item == EDIT_FILTER_LITRES
             || (!user_menu && (item < EDIT_PREBREW || prebrew_done));
    if (last) { leave_requested = true; return; }

    if (item == EDIT_ON_HOUR  && !time_used(schedule.on_hour))  item++;   /* no minutes */
    if (item == EDIT_OFF_HOUR && !time_used(schedule.off_hour)) item++;
    if (item == EDIT_OFF_MINUTE && !time_used(schedule.on_hour)) item++;  /* no day off */

    if (prebrew_done)                 item = EDIT_PHONE;
    else if (item == EDIT_CLOSED_DAY) item = EDIT_COFFEE_TEMP;
    else                              item++;
    name_position = 0;
    item_load();
}

static void open_editor(uint8_t first_item)
{
    menu = MENU_EDIT;
    item = first_item;
    user_menu = (first_item == EDIT_START);
    name_position = 0;
    item_load();
    timeout   = MENU_TIMEOUT;
    repeat_up = SECONDS(10);
}

static bool step_wanted(uint8_t key, uint8_t *repeat, bool repeats)
{
    if (key_take_press(key)) { *repeat = REPEAT_DELAY; return true; }
    if (repeats && key_long(key) && *repeat == 0) { *repeat = 1; return true; }
    return false;
}

static void edit(void)
{
    range_t r = item_range();
    if (step_wanted(KEY_UP, &repeat_up, r.repeats)) {
        timeout = MENU_TIMEOUT;
        if (value + r.step <= r.max) value += r.step;
        else if (r.wraps)            value = r.min;       /* wrap round */
    }
    if (step_wanted(KEY_DOWN, &repeat_down, r.repeats)) {
        timeout = MENU_TIMEOUT;
        if (value >= r.min + r.step) value -= r.step;
        else if (r.wraps)            value = r.max;
    }
    if (key_take_press(KEY_ENTER)) {
        item_save();
        link_item_changed(item);
        timeout = MENU_TIMEOUT;
        if (item == EDIT_NAME || item == EDIT_PHONE) {
            name_position = (name_position + 1) % 16;
            item_load();
        } else if ((item >= EDIT_START && item <= EDIT_CLOSED_DAY) || item >= EDIT_COUNTERS) {
            item_next();
        }
    } else if (item == EDIT_START && key_take_press(KEY_FN)) {
        leave_requested = true;
    } else if (key_take_press(KEY_FN)) {
        item_save();
        link_item_changed(item);
        timeout = MENU_TIMEOUT;
        item_next();
    }
}

/* For the serial link, with no menu open: read or store one item exactly as
 * the menus do, with the same limits and the same side effects.            */
uint16_t menu_read_item(uint8_t which)
{
    uint8_t keep = item;
    uint16_t keep_value = value;
    item = which;
    item_load();
    uint16_t v = value;
    item = keep;
    value = keep_value;
    return v;
}

bool menu_store_item(uint8_t which, uint16_t v)
{
    uint8_t keep = item;
    uint16_t keep_value = value;
    item = which;
    range_t r = item_range();
    bool ok = v >= r.min && v <= r.max;
    if (ok) { value = v; item_save(); }
    item = keep;
    value = keep_value;
    return ok;
}

/* ---- Teach mode --------------------------------------------------------- */

static void stop_drinks(void)
{
    brew_set_idle(machine_is_on());
    tea_set_idle(machine_is_on());
    outputs_stop_all_but_machine_on();
    alarm_clear(ALARM_FLOWMETER);
}

static void open_teach_mode(void)
{
    stop_drinks();
    menu = MENU_TEACH;
    teach_result = TEACH_NOTHING;
    timeout = MENU_TIMEOUT;
    teach_seconds = TEACH_WAIT_S;
}

static void teach(void)
{
    if (teach_seconds == 0) { leave_requested = true; return; }
    if (key_take_press(KEY_FN)) {               /* stops a drink, stores no dose */
        stop_drinks();
        open_editor(EDIT_START);
        return;
    }
    timeout = MENU_TIMEOUT;                     /* only the 30 s wait counts */
    if (!drinks_idle()) teach_seconds = TEACH_WAIT_S;
}

/* ---- Opening and closing ------------------------------------------------ */

static void leave_menu(void)
{
    leave_requested = false;
    stop_drinks();
    menu_reset_fn();
    menu = MENU_NONE;
}

void menu_open_shortcut(uint8_t key)
{
    if (key == 2)              open_editor(EDIT_COFFEE_TEMP);
    if (key == KEY_STEAM_MENU) open_editor(EDIT_STEAM_TEMP);
    if (key == 4) {                     /* pre-brewing stays in the user menu */
        if (FN4_SCALE) scale_toggle();
        else           open_editor(EDIT_PREBREW);
    }
}

void menu_open_after_hold(void)
{
    if (machine_is_on()) open_teach_mode();
    else                 open_editor(EDIT_LANGUAGE);
}

void menu_handle_fn(void)
{
    if (!machine_started() || drain_active()) return;
    if (menu_active()) {
        if (timeout == 0 || leave_requested) leave_menu();
        return;
    }
    if (COMBINATION_FIRST) return;              /* the rest is in buttons.c */
    if (!drinks_idle()) return;

    if (!machine_is_on() && key_take_press(KEY_POWER)) machine_power_on();

    if (!key_held(KEY_FN)) return;
    if (key_take_press(KEY_FN)) {
        fn_timer = machine_is_on() ? TEACH_HOLD : TECH_MENU_HOLD;
        fn_armed = true;
        return;
    }
    if (machine_is_on()) {
        if (key_take_press(KEY_POWER))      machine_power_off();
        if (key_take_press(2))              menu_open_shortcut(2);
        if (key_take_press(KEY_STEAM_MENU)) menu_open_shortcut(KEY_STEAM_MENU);
        if (key_take_press(4))              menu_open_shortcut(4);
    }
    if (fn_timer == 0 && fn_armed) {
        fn_armed = false;
        menu_open_after_hold();
    }
}

void menu_update(void)
{
    if (!machine_started()) return;
    if (menu == MENU_TEACH) teach();
    if (menu == MENU_EDIT)  edit();
}
