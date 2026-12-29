/* heating.c - decides which heater may run.
 *
 * Both heaters stay off unless ALL of these are true:
 *   machine on, boiler level reached, tank not empty, no fill time-out,
 *   level probe not locked by a boiler drain (see core/drain.h),
 *   both temperature probes healthy: a fault in either one stops both heaters.
 * On top of that the steam heater waits if the boiler has been filling for
 * more than 30 s.                                                          */
#include "config.h"
#include "vitals/heating.h"
#include "vitals/pid.h"
#include "io/outputs.h"
#include "io/sensors.h"
#include "core/settings.h"
#include "vitals/alarms.h"
#include "app/machine.h"
#include "io/timing.h"
#include "vitals/water.h"

#define PID_WINDOW     SECONDS(2)       /* on-time is a share of this        */
#define MIN_PAUSE      SECONDS(3)       /* minimum heater rest, see below    */

static uint8_t window_timer;
static uint8_t on_time[2];
static uint8_t pause[2];
static uint8_t output[2];               /* % of the window, for the serial link */
static bool    ready;

/* Which boilers use PID: any gain above zero. With all gains zero the
 * heater is a plain thermostat.                                            */
static bool uses_pid(uint8_t b)
{
    return settings.kp[b] || settings.ki[b] || settings.kd[b];
}

void heating_tick(void)
{
    COUNT_DOWN(window_timer);
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
        COUNT_DOWN(on_time[b]);
        COUNT_DOWN(pause[b]);
    }
}

bool heating_coffee_ready(void) { return ready; }
void heating_forget_ready(void) { ready = false; }

static bool heater_is_on(uint8_t b)
{
    return b == COFFEE ? coffee_heater_is_on() : relay_is_on(RELAY_STEAM_HEATER);
}

static void heater_set(uint8_t b, bool on)
{
    if (b == COFFEE) coffee_heater_set(on);
    else if (on)     relay_on(RELAY_STEAM_HEATER);
    else             relay_off(RELAY_STEAM_HEATER);
}

/* 1.16 enforces a 3 s rest for the coffee heater in thermostat mode and for
 * the steam heater in PID mode.                                            */
static void heater_request_on(uint8_t b)
{
    bool needs_rest = (b == COFFEE) ? !uses_pid(b) : uses_pid(b);
    if (!needs_rest)          heater_set(b, true);
    else if (heater_is_on(b)) pause[b] = MIN_PAUSE;
    else if (pause[b] == 0)   heater_set(b, true);
}

static void regulate(uint8_t b)
{
    uint16_t setpoint = settings.setpoint[b];
    uint16_t measured = temperature(b);

    if (!uses_pid(b)) {
        if (measured > setpoint) heater_set(b, false);
        else                     heater_request_on(b);
        output[b] = heater_is_on(b) ? 100 : 0;
    } else if (window_timer == 0) {
        on_time[b] = pid_on_time(b, setpoint, measured, PID_WINDOW);
        output[b] = on_time[b] * (100 / PID_WINDOW);
    } else if (on_time[b]) {
        heater_request_on(b);
    } else {
        heater_set(b, false);
    }
}

void heating_off(void)
{
    pause[COFFEE] = pause[STEAM] = 0;
    heater_set(COFFEE, false);
    heater_set(STEAM, false);
}

#define ALARMS_PROBES (ALARM_COFFEE_PROBE | ALARM_STEAM_PROBE)
#if BOILER_DRAIN
#define ALARMS_BLOCKING_HEAT (ALARM_NO_WATER | ALARM_LEVEL_PROBE | ALARMS_PROBES)
#else
#define ALARMS_BLOCKING_HEAT (ALARM_NO_WATER | ALARMS_PROBES)
#endif

static bool coffee_at_temperature(void)
{
    uint16_t set = settings.setpoint[COFFEE], now = temperature(COFFEE);
#if READY_WITHIN
    uint8_t margin = settings.fahrenheit ? READY_WITHIN * 9 / 5 : READY_WITHIN;
    return now >= set - margin && now <= set + margin;
#else
    return now > set - (settings.fahrenheit ? 90 : 50);
#endif
}

void heating_update(void)
{
    if (!machine_is_on() || !water_boiler_filled() || alarm_active(ALARMS_BLOCKING_HEAT)) {
        heater_set(COFFEE, false);
        heater_set(STEAM, false);
        output[COFFEE] = output[STEAM] = 0;
        return;
    }

    if (coffee_at_temperature()) ready = true;
    regulate(COFFEE);

    bool wait_for_coffee = settings.one_heater_at_a_time && heater_is_on(COFFEE);
    if (wait_for_coffee || !water_steam_heating_allowed()) {
        heater_set(STEAM, false);
        output[STEAM] = 0;
    } else
        regulate(STEAM);

    if (window_timer == 0) window_timer = PID_WINDOW;
}

/* A heater that is off because the regulation says so is not blocked: with
 * HALF heating the steam heater also just waits for the coffee heater.      */
uint8_t heating_output(uint8_t boiler) { return output[boiler]; }

bool heating_blocked(void)
{
    return !machine_is_on() || !water_boiler_filled() || alarm_active(ALARMS_BLOCKING_HEAT);
}
