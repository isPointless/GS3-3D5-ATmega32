/* tea.c - see tea.h. */
#include "core/tea.h"
#include "core/brew.h"
#include "core/drain.h"
#include "io/keypad.h"
#include "io/outputs.h"
#include "core/settings.h"
#include "core/statistics.h"
#include "io/flow.h"
#include "vitals/alarms.h"
#include "rs232/link.h"
#include "app/menu.h"
#include "io/timing.h"
#include "vitals/water.h"

#define TEACH_SECONDS        200        /* longest time that can be taught    */
#define TEA_PULSES_PER_TICK    6        /* estimate for the water counter     */

static bool     running;
static uint16_t timer;

void tea_set_idle(bool machine_on) { (void)machine_on; running = false; }
bool tea_running(void)  { return running; }
bool drinks_idle(void)  { return !brew_running() && !running; }

void tea_tick(void)
{
    COUNT_DOWN(timer);
    if (relay_is_on(RELAY_TEA_VALVE) && !drain_active()) flow_add_estimate(TEA_PULSES_PER_TICK);
}

void tea_start(void)
{
    if (!water_supply_ok() || !link_confirm(KEY_TEA)) return;
    statistics_count_tea();
    teach_result = TEACH_NOTHING;
    timer = SECONDS(menu_is_teaching() ? TEACH_SECONDS : doses.tea_seconds);
    running = true;
}

void tea_stop(void)
{
    relay_off(RELAY_TEA_VALVE);
    pump_release();
    if (menu_is_teaching()) {
        doses.tea_seconds = TEACH_SECONDS - timer / 10;
        taught[4] = true;
        teach_result = TEACH_TIME;
        settings_save_field(&doses.tea_seconds, 1);
    }
    running = false;
}

void tea_update(void)
{
    if (!running) return;
    if (alarm_active(ALARM_FILL_TIMEOUT)) { tea_stop(); return; }
    relay_on(RELAY_TEA_VALVE);
    if (settings.tea_with_pump) relay_on(RELAY_PUMP);
    if (timer == 0) tea_stop();
}
