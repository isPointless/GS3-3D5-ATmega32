/* brew.c - see brew.h. */
#include "config.h"
#include "core/brew.h"
#include "core/tea.h"
#include "io/keypad.h"
#include "io/outputs.h"
#include "core/settings.h"
#include "core/statistics.h"
#include "io/flow.h"
#include "core/scale.h"
#include "app/notice.h"
#include "vitals/alarms.h"
#include "rs232/link.h"
#include "app/machine.h"
#include "app/menu.h"
#include "io/timing.h"
#include "vitals/water.h"

#define SHOT_LIMIT      SECONDS(120)
#define CLEAN_CYCLES    15
#define CLEAN_STEP      SECONDS(5)

static brew_phase_t phase;
static uint8_t  active_key;
static uint8_t  step_timer;             /* pre-brew and cleaning steps */
static uint16_t shot_timer;
static uint8_t  clean_cycles_left;
static uint8_t  seconds;
static uint8_t  limit, end_reason;
static bool     volume_only;            /* "NO SCALE, CONTINUE?" answered */
static uint16_t target_weight;
static uint16_t start_pulses, pour_target;
uint8_t fn_timer;
bool taught[5];
teach_result_t teach_result;

brew_phase_t brew_phase(void)     { return phase; }
bool    brew_running(void)        { return phase > BREW_IDLE; }
uint8_t brew_active_key(void)     { return active_key; }
void    brew_forget_key(void)     { active_key = 0; }
uint8_t brew_seconds(void)        { return seconds; }
uint8_t  brew_limit(void)         { return limit; }
uint16_t brew_target_weight(void) { return target_weight; }
uint16_t brew_pulses(void)        { return flow_pulses() - start_pulses; }
uint8_t  brew_end_reason(void)    { return end_reason; }

/* Also when switching off, or when FN leaves teach mode. */
void brew_set_idle(bool on)
{
    if (brew_running()) {
        end_reason = on ? END_KEY : END_OFF;
        link_event(EVENT_SHOT_END, end_reason, brew_pulses(), scale_in_cup());
    }
    phase = on ? BREW_IDLE : BREW_DISABLED;
}

bool brew_needs_scale(uint8_t key)
{
    return key <= 4 && weights.weight[key - 1] && weights.scale_on && !scale_live();
}

void brew_tick(void)
{
    COUNT_DOWN(fn_timer);
    COUNT_DOWN(step_timer);
    COUNT_DOWN(shot_timer);
}

void brew_second(void)
{
    if (phase == BREW_PREBREW || phase == BREW_POURING) seconds++;
}

static void valve_open(void)  { relay_on(RELAY_BREW_VALVE); }

static void valve_close(void)
{
    relay_off(RELAY_BREW_VALVE);
    water_delay_fill_after_shot();
}

static uint16_t dose_for(uint8_t key)
{
    if (menu_is_teaching()) return DOSE_CONTINUOUS;
    uint16_t dose = doses.dose[key - 1];
    return limit == LIMIT_WEIGHT ? (uint32_t)dose * weights.backup_percent / 100 : dose;
}

static void start_pouring(uint16_t pulses)
{
    pour_target = pulses;
    flow_set_target(pulses);
    shot_timer = SHOT_LIMIT;
    phase = BREW_POURING;
}

static void start_shot(uint8_t key)
{
    flow_watchdog_restart();
    active_key = key;
    start_pulses = flow_pulses();
    scale_shot_start();
    limit = LIMIT_VOLUME;
    target_weight = 0;
    if (key <= 4 && !menu_is_teaching() && !volume_only && weights.weight[key - 1] && scale_live()) {
        limit = LIMIT_WEIGHT;
        target_weight = weights.weight[key - 1];
    }
    link_event(EVENT_SHOT_START, key, limit == LIMIT_WEIGHT, target_weight);
    teach_result = TEACH_NOTHING;
    seconds = 0;
    shot_timer = SHOT_LIMIT;
    valve_open();
    relay_on(RELAY_PUMP);
    statistics_count_shot(key);

    if (key == KEY_FN) {
        start_pouring(DOSE_CONTINUOUS);
    } else if (settings.prebrew) {
        step_timer = settings.prebrew_on[key - 1] + settings.prebrew_off[key - 1];
        phase = BREW_PREBREW;
    } else {
        start_pouring(dose_for(key));
    }
}

static void start_cleaning(void)
{
    step_timer = CLEAN_STEP;
    clean_cycles_left = CLEAN_CYCLES;
    phase = BREW_CLEAN_ON;
    fn_timer = 0;
}

static void request_shot(uint8_t key)
{
    if (!water_supply_ok()) {
        if (IGNORE_EARLY_FN_TAP && key == KEY_FN) fn_timer = 0;
        return;
    }

    if (!COMBINATION_FIRST && key == 1 && key_held(KEY_FN)) {     /* FN + 1 */
        start_cleaning();
        return;
    }
    bool dose_set = menu_active() || doses.dose[key - 1] != 0;
    if (dose_set && link_confirm(key)) start_shot(key);
    if (key == KEY_FN) fn_timer = 0;
}

/* Stop the shot. stop_key = key pressed to stop it, 0 = stopped by itself. */
static void finish_shot(uint8_t stop_key)
{
    if (!brew_running()) return;
    bool poured = phase == BREW_POURING;
    uint16_t pulses = DOSE_CONTINUOUS - flow_target();
    if (PREBREW_STOP_STOPS_PUMP) phase = BREW_IDLE;            /* or the pump runs on in pre-brew */
    valve_close();
    pump_release();
    fn_timer = 0;
    alarm_clear(ALARM_FLOWMETER);

    teach_result = TEACH_NOT_STORED;
    if (IGNORE_ZERO_DOSE && poured && pulses == 0) {
        poured = false;
        teach_result = TEACH_NO_FLOW;
    }
    if (poured && menu_is_teaching() && active_key && end_reason != END_MODULE) {
        doses.dose[active_key - 1] = pulses;
        taught[active_key - 1] = true;
        teach_result = TEACH_DOSE;
        settings_save_field(&doses.dose[active_key - 1], sizeof(uint16_t));
        link_setting_changed(SETTING_DOSE + active_key - 1, pulses);
        if (LINK_PROTOCOL) {                    /* the module's limit for this dose */
            weights.taught[active_key - 1] = pulses;
            settings_save_field(&weights.taught[active_key - 1], sizeof(uint16_t));
        }
        if (LINK_PROTOCOL && active_key <= 4) {     /* with a scale also the weight, else none */
            int16_t  w = scale_in_cup();
            uint16_t keep = scale_live() && w >= WEIGHT_TEACH_MIN ? (w > 1500 ? 1500 : w) : 0;
            weights.weight[active_key - 1] = keep;
            settings_save_field(&weights.weight[active_key - 1], sizeof(uint16_t));
            link_setting_changed(SETTING_WEIGHT + active_key - 1, keep);
        }
    }
    phase = (stop_key == KEY_FN) ? BREW_WAIT_RELEASE : BREW_IDLE;
    if (end_reason == END_BACKUP) notice_show(NOTICE_STOPPED_VOLUME);
    link_event(EVENT_SHOT_END, end_reason, brew_pulses(), scale_in_cup());
}

static void end_shot(uint8_t reason, uint8_t stop_key)
{
    end_reason = reason;
    finish_shot(stop_key);
}

void brew_request(uint8_t key) { request_shot(key); }
void brew_request_volume(uint8_t key) { volume_only = true; request_shot(key); volume_only = false; }
void brew_stop(uint8_t key)    { end_shot(phase == BREW_PREBREW ? END_PREBREW : END_KEY, key); }
void brew_stop_by_module(void) { end_shot(END_MODULE, 0); }
void brew_request_cleaning(void) { if (water_supply_ok()) start_cleaning(); }

/* FN acts when it is released, so holding it can open menus instead. */
static bool fn_tapped(void)
{
    if (key_fresh(KEY_FN)) fn_timer = SECONDS(10);
    return key_up(KEY_FN) && fn_timer;
}

static void handle_start_keys(void)
{
    if (!menu_active() && fn_tapped()) { request_shot(KEY_FN); return; }

    uint8_t first = menu_active() ? KEY_FN : 4;
    for (uint8_t key = first; key >= 1; key--) {
        if (key_take_press(key)) {
            if (!menu_active() || drinks_idle()) request_shot(key);
            return;
        }
    }
}

void brew_handle_keys(void)
{
    if (!machine_is_on()) return;
    if (menu_active() && !menu_is_teaching()) return;

    if (phase == BREW_IDLE) {
        handle_start_keys();
    } else {
        for (uint8_t key = 1; key <= KEY_FN; key++)
            if (key_take_press(key)) { brew_stop(key); break; }
    }

    if (key_take_press(KEY_TEA)) {
        if (tea_running())                          tea_stop();
        else if (!menu_active() || drinks_idle())   tea_start();
    }
}

static void check_flow(void)
{
    if (flow_watchdog() == 0)                   alarm_set(ALARM_FLOWMETER);
    if (flow_watchdog() == FLOW_WATCHDOG_TICKS) alarm_clear(ALARM_FLOWMETER);
}

/* A weight shot: stop at the weight. Scale lost: go on to the volume. */
static void check_weight(void)
{
    if (limit != LIMIT_WEIGHT) return;
    if (scale_live()) {
        if (scale_in_cup() >= (int16_t)target_weight) end_shot(END_WEIGHT, 0);
        return;
    }
    limit = LIMIT_VOLUME_SCALE_LOST;
    link_event(EVENT_SCALE_LOST, active_key, brew_pulses(), 0);
    if (phase != BREW_POURING) return;          /* pre-brewing: pours the volume next */
    uint16_t dose = doses.dose[active_key - 1];
    uint16_t done = pour_target - flow_target();
    if (done >= dose) { end_shot(END_VOLUME, 0); return; }
    pour_target = dose;
    flow_set_target(dose - done);
}

void brew_update(void)
{
    if (!brew_running()) return;
    if (alarm_active(ALARM_FILL_TIMEOUT)) { end_shot(END_FILL_TIMEOUT, 0); return; }

    switch (phase) {
    case BREW_PREBREW:
        check_weight();
        if (!brew_running()) break;
        if (step_timer == 0) {
            start_pouring(dose_for(active_key));
            valve_open();
        } else if (step_timer < settings.prebrew_off[active_key - 1]) {
            valve_close();                          /* pause, pump keeps running */
        }
        break;
    case BREW_POURING:
        check_flow();
        check_weight();
        if (!brew_running()) break;
        if (flow_target() == 0) end_shot(limit == LIMIT_WEIGHT ? END_BACKUP : END_VOLUME, 0);
        else if (shot_timer == 0) end_shot(END_TIME, 0);
        break;
    case BREW_WAIT_RELEASE:
        if (key_up(KEY_FN)) phase = BREW_IDLE;
        break;
    case BREW_CLEAN_ON:
        if (step_timer) {
            valve_open();
            relay_on(RELAY_PUMP);
        } else {
            if (clean_cycles_left) {
                clean_cycles_left--;
                step_timer = CLEAN_STEP;
            }
            phase = BREW_CLEAN_OFF;
        }
        break;
    case BREW_CLEAN_OFF:
        valve_close();
        pump_release();
        if (step_timer) break;
        if (clean_cycles_left == 0) {
            phase = BREW_IDLE;
        } else {
            step_timer = CLEAN_STEP;
            phase = BREW_CLEAN_ON;
        }
        break;
    default:
        break;
    }
}
