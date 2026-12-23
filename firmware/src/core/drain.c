/* drain.c - see drain.h. */
#include "core/drain.h"
#if BOILER_DRAIN
#include "app/machine.h"
#include "app/menu.h"
#include "core/settings.h"
#include "io/keypad.h"
#include "io/outputs.h"
#include "io/sensors.h"
#include "io/timing.h"
#include "vitals/alarms.h"

#define HOLD_TIME       DRAIN_HOLD
#define COUNTDOWN_TIME  SECONDS(DRAIN_COUNTDOWN_S)
#define MESSAGE_TIME    SECONDS(10)
#define DRAIN_TIME      SECONDS(DRAIN_LIMIT_S)
#define DRY_TIME        SECONDS(1)      /* probe dry this long = it works     */
#define PROBE_TEST_TIME SECONDS(30)     /* by then the probe must read dry    */

_Static_assert(DRAIN_LIMIT_S > 30 && DRAIN_LIMIT_S <= 255, "drain time limit");

static drain_phase_t phase;
static uint16_t timer;
static uint8_t  hold_timer = HOLD_TIME;
static uint8_t  dry_timer  = DRY_TIME;
static uint16_t open_time;              /* valve open since the probe last read dry */
static bool     was_locked;             /* before this drain */

drain_phase_t drain_phase(void) { return phase; }
bool drain_active(void) { return phase >= DRAIN_RELEASE && phase <= DRAIN_OPEN; }
uint8_t drain_seconds_left(void) { return (timer + 9) / 10; }

static void enter(drain_phase_t new_phase, uint16_t time)
{
    phase = new_phase;
    timer = time;
}

static void lock_set(void)
{
    alarm_set(ALARM_LEVEL_PROBE);
    stored_probe_lock_write(true);
}

static void lock_clear(void)
{
    alarm_clear(ALARM_LEVEL_PROBE);
    stored_probe_lock_write(false);
}

void drain_startup(bool clear_lock)
{
    if (clear_lock)                    lock_clear();
    else if (stored_probe_lock_read()) alarm_set(ALARM_LEVEL_PROBE);
}

void drain_tick(void)
{
    COUNT_DOWN(timer);
    COUNT_DOWN(hold_timer);
    COUNT_DOWN(dry_timer);
    if (phase == DRAIN_OPEN && open_time < DRAIN_TIME) open_time++;
}

static bool any_key_pressed(void)
{
    bool pressed = false;
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key_take_press(key)) pressed = true;
    return pressed;
}

static bool all_keys_up(void)
{
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (!key_up(key)) return false;
    return true;
}

static void close_valve(void)
{
    /* Several short drains count as one long one. */
    bool long_enough = open_time >= PROBE_TEST_TIME;
    relay_off(RELAY_TEA_VALVE);
    if (alarm_active(ALARM_LEVEL_PROBE) && (long_enough || was_locked)) {
        enter(DRAIN_PROBE_BAD, 0);
        return;
    }
    lock_clear();                       /* short drain: the probe may be right */
    enter(DRAIN_ENDED, 0);
}

static void check_start_keys(void)
{
    if (!key_held(KEY_FN) || !key_held(KEY_DRAIN)) { hold_timer = HOLD_TIME; return; }
    if (hold_timer) return;
    hold_timer = HOLD_TIME;
    menu_reset_fn();                    /* the same FN press opens no menu */
    if (temperature(STEAM) < to_display_unit(DRAIN_MIN_TEMP)) enter(DRAIN_TOO_COLD, MESSAGE_TIME);
    else                                                      enter(DRAIN_RELEASE, 0);
}

void drain_update(void)
{
    /* The probe has proved that it can read dry: release the lock. If the
     * machine is on, the boiler must first be filled completely.            */
    if (boiler_probe_wet()) {
        dry_timer = DRY_TIME;
    } else if (dry_timer == 0) {
        open_time = 0;
        if (alarm_active(ALARM_LEVEL_PROBE)) {
            lock_clear();
            if (machine_is_on()) machine_back_to_filling();
        }
    }

    if (machine_state() != STATE_STANDBY || menu_active()) {
        if (phase == DRAIN_OPEN) close_valve();
        phase = DRAIN_IDLE;
        hold_timer = HOLD_TIME;
        return;
    }

    switch (phase) {
    case DRAIN_IDLE:
    case DRAIN_ENDED:
    case DRAIN_PROBE_BAD:
        check_start_keys();
        break;
    case DRAIN_RELEASE:
        if (all_keys_up()) enter(DRAIN_COUNTDOWN, COUNTDOWN_TIME);
        break;
    case DRAIN_COUNTDOWN:
        if (any_key_pressed()) { enter(DRAIN_IDLE, 0); break; }
        if (timer) break;
        was_locked = alarm_active(ALARM_LEVEL_PROBE);
        lock_set();
        dry_timer = DRY_TIME;
        enter(DRAIN_OPEN, DRAIN_TIME);
        relay_on(RELAY_TEA_VALVE);
        break;
    case DRAIN_OPEN:
        if (any_key_pressed() || timer == 0) close_valve();
        break;
    case DRAIN_TOO_COLD:
        if (timer == 0) phase = DRAIN_IDLE;
        break;
    }
}
#endif
