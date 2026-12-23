/* water.c - see water.h. */
#include "vitals/water.h"
#include "io/outputs.h"
#include "io/sensors.h"
#include "core/settings.h"
#include "vitals/alarms.h"
#include "io/timing.h"
#include "app/machine.h"
#include "core/brew.h"
#include "core/tea.h"

#define FILL_TIMEOUT_S         120
#define STEAM_HEAT_MIN_LEFT_S   90      /* 30 s of filling used up */
#define TANK_EMPTY_DELAY       SECONDS(5)
#define TANK_REFILLED_DELAY    SECONDS(2)
#define AFTER_SHOT_DELAY       SECONDS(1)

static bool     filled;
static uint16_t fill_seconds_left;
static uint8_t  start_fill_timer, stop_fill_timer;
static uint8_t  tank_empty_timer, tank_ok_timer;

static uint8_t start_delay(void) { return SECONDS(settings.fill_start_delay_s); }
static uint8_t stop_delay(void)  { return SECONDS(settings.fill_stop_delay_s); }

void water_start(void)
{
    fill_seconds_left = FILL_TIMEOUT_S;
    stop_fill_timer   = stop_delay();
    start_fill_timer  = start_delay();
    tank_ok_timer     = TANK_REFILLED_DELAY;
    tank_empty_timer  = TANK_EMPTY_DELAY;
}

void water_forget_filled(void) { filled = false; }
bool water_boiler_filled(void) { return filled; }

bool water_supply_ok(void)
{
    return !alarm_active(ALARM_NO_WATER) && (filled || tank_ok_timer == 0);
}

bool water_steam_heating_allowed(void)
{
    return fill_seconds_left >= STEAM_HEAT_MIN_LEFT_S;
}

void water_tick(void)
{
    COUNT_DOWN(tank_ok_timer);
    COUNT_DOWN(tank_empty_timer);
    COUNT_DOWN(stop_fill_timer);
    COUNT_DOWN(start_fill_timer);
}

void water_second(void) { COUNT_DOWN(fill_seconds_left); }

void water_delay_fill_after_shot(void)
{
    if (start_fill_timer < AFTER_SHOT_DELAY) start_fill_timer = AFTER_SHOT_DELAY;
}

void pump_release(void)
{
    uint8_t users = RELAY_BREW_VALVE | RELAY_FILL_VALVE;
    if (settings.tea_with_pump) users |= RELAY_TEA_VALVE;
    if (brew_phase() == BREW_PREBREW) return;       /* pump runs through the pause */
    if (relay_is_on(users)) return;
    relay_off(RELAY_PUMP);
}

static void stop_filling(void)
{
    relay_off(RELAY_FILL_VALVE);
    pump_release();
}

static void check_tank(void)
{
    if (!settings.tank_present) {
        tank_ok_timer = 0;
        alarm_clear(ALARM_TANK_EMPTY);
    } else if (tank_probe_wet()) {
        tank_empty_timer = TANK_EMPTY_DELAY;
        if (tank_ok_timer == 0) alarm_clear(ALARM_TANK_EMPTY);
    } else {
        tank_ok_timer = TANK_REFILLED_DELAY;
        if (tank_empty_timer == 0) {
            fill_seconds_left = FILL_TIMEOUT_S;
            alarm_set(ALARM_TANK_EMPTY);
            if (drinks_idle()) machine_back_to_filling();
        }
    }
}

static void fill_boiler(void)
{
    if (boiler_probe_wet()) {
        start_fill_timer = start_delay();
        if (stop_fill_timer) return;
        filled = true;
        stop_filling();
        fill_seconds_left = FILL_TIMEOUT_S;
        return;
    }
    stop_fill_timer = stop_delay();
    if (start_fill_timer) return;
    relay_on(RELAY_FILL_VALVE | RELAY_PUMP);
    if (fill_seconds_left == 0) {
        alarm_set(ALARM_FILL_TIMEOUT);
        filled = true;                /* as 1.16; the alarm still blocks heating */
        stop_filling();
    }
}

void water_update(void)
{
    if (!machine_is_on()) { stop_filling(); return; }
    check_tank();

    if (alarm_active(ALARM_NO_WATER))      { stop_filling(); return; }
    if (!filled && tank_ok_timer)          { stop_filling(); return; }

    if (brew_running()) {                  /* never fill during a shot */
        stop_filling();
        start_fill_timer  = start_delay();
        stop_fill_timer   = stop_delay();
        fill_seconds_left = FILL_TIMEOUT_S;
        return;
    }
    fill_boiler();
}
