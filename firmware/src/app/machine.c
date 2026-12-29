/* machine.c - see machine.h. The state is stored; what happens after a power
 * cut depends on STANDBY_AFTER_POWER_CUT.                                  */
#include "config.h"
#include "app/machine.h"
#include "vitals/alarms.h"
#include "core/brew.h"
#include "core/drain.h"
#include "vitals/heating.h"
#include "io/keypad.h"
#include "app/menu.h"
#include "io/outputs.h"
#include "vitals/pid.h"
#include "io/rtc.h"
#include "io/sensors.h"
#include "core/settings.h"
#include "core/statistics.h"
#include "core/tea.h"
#include "core/warmup.h"
#include "io/timing.h"
#include "vitals/water.h"

#define STARTUP_TIME 35                 /* 3.5 s to hold start-up keys */

static machine_state_t state = STATE_STARTING;
static uint8_t startup_timer = STARTUP_TIME;
static bool factory_reset, clear_probe_lock;
static bool probe_test_levels;
static bool auto_on_done, auto_off_done;     /* act once per matching minute */
uint8_t power_cause;

machine_state_t machine_state(void) { return state; }
bool machine_is_on(void)            { return state >= STATE_FILLING; }
bool machine_probe_test_levels(void) { return probe_test_levels; }
bool machine_started(void)          { return state >= STATE_STANDBY; }
void machine_tick(void)             { COUNT_DOWN(startup_timer); }

static void set_state(machine_state_t new_state)
{
    if (state == new_state) return;
    state = new_state;
    stored_state_write(new_state);
}

static void prepare_drinks(bool on)
{
    brew_set_idle(on);
    tea_set_idle(on);
    sensors_restart_coffee_probe_check();
    alarm_clear(ALARM_FLOWMETER);
    brew_forget_key();
}

void machine_power_on(void)
{
    set_state(STATE_FILLING);
    prepare_drinks(true);
    alarm_clear(ALARM_CORRUPT_DATA | ALARM_NO_WATER);
    menu_reset_fn();
    statistics_check_filter();
    water_forget_filled();
    heating_forget_ready();
    warmup_start();
    water_start();
}

void machine_power_off(void)
{
    set_state(STATE_STANDBY);
    warmup_stop();
    prepare_drinks(false);
    water_forget_filled();
    heating_forget_ready();
    for (uint8_t i = 0; i < 5; i++) taught[i] = false;
    outputs_stop_all_but_machine_on();
    relay_off(RELAY_MACHINE_ON);
    heating_off();
}

void machine_back_to_filling(void)
{
    set_state(STATE_FILLING);
    water_forget_filled();
    heating_forget_ready();
}

/* ---- Start-up ---------------------------------------------------------- */

/* Outputs stay off in the probe test: this only turns the page. */
static void probe_test_keys(void)
{
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key_take_press(key)) probe_test_levels = !probe_test_levels;
}

static void start_probe_test(void)
{
    state = STATE_PROBE_TEST;
    settings_load_sensitivity();
    key_mark_long(4);                   /* still down: not a new press */
    key_mark_long(6);
}

void machine_startup(void)
{
    if (state == STATE_PROBE_TEST) { probe_test_keys(); return; }
    if (state != STATE_STARTING) return;

    if (key_held(1) && key_held(3) && key_held(5)) factory_reset = true;
    if (key_held(3) && key_held(4)) statistics_reset_filter();
    if (key_held(1) && key_held(2)) statistics_reset_service();
    if (BOILER_DRAIN && key_held(2) && key_held(5)) clear_probe_lock = true;
    if (key_held(4) && key_held(6)) { start_probe_test(); return; }
    if (startup_timer) return;

    rtc_poll();
    alarm_clear(ALARM_CLOCK_INVALID);
    rtc_decode();

    if (factory_reset) {
        stored_state_write(STATE_STARTING);
        rtc_set_default_time();
        settings_factory_reset();
        statistics_reset_filter();
        alarm_clear(ALARM_CLOCK_INVALID | ALARM_CORRUPT_DATA);
        set_state(STATE_RESET_DONE);
        return;
    }

    settings_load();
    pid_load_gains();
    statistics_load();
    drain_startup(clear_probe_lock);

    uint8_t stored = stored_state_read();
    bool was_on = !STANDBY_AFTER_POWER_CUT && (stored == STATE_FILLING || stored == STATE_READY);
    state = stored > 0 && stored < 7 ? stored : STATE_STANDBY;
    if (KEEP_SETTINGS_COPY) stored_state_write(state);   /* adds the mark, see settings.c */
    power_cause = POWER_AT_START;
    if (was_on && !alarm_active(ALARM_CORRUPT_DATA)) machine_power_on();
    else                                             machine_power_off();
}

/* ---- Clock schedule ---------------------------------------------------- */

static void check_auto_off(void)
{
    bool now = schedule.off_hour == clock_now.hour && schedule.off_minute == clock_now.minute;
    if (now && !auto_off_done) { power_cause = POWER_BY_SCHEDULE; machine_power_off(); }
    auto_off_done = now;
}

static void check_auto_on(void)
{
    bool now = schedule.on_hour == clock_now.hour && schedule.on_minute == clock_now.minute
            && schedule.closed_day != clock_now.weekday;
    if (now && !auto_on_done) { power_cause = POWER_BY_SCHEDULE; machine_power_on(); }
    auto_on_done = now;
}

void machine_update(void)
{
    if (machine_is_on()) {
        relay_on(RELAY_MACHINE_ON);
        if (rtc_minute_changed()) check_auto_off();
        if (state == STATE_FILLING && water_boiler_filled()) set_state(STATE_READY);
    }
    if (state == STATE_STANDBY && !alarm_active(ALARM_CORRUPT_DATA)) {
        relay_off(RELAY_MACHINE_ON);
        if (!drain_active() && rtc_minute_changed()) check_auto_on();
    }
}
