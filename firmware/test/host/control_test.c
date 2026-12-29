/* control_test.c - runs the real control code on a PC with a pretend board.
 * Every boot is a separate process; only the EEPROM survives, as on the chip.
 * Not covered: the display, real pressure, real probes, relay hardware.     */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <avr/io.h>
#include "app/buttons.h"
#include "app/machine.h"
#include "app/menu.h"
#include "core/brew.h"
#include "core/drain.h"
#include "core/settings.h"
#include "core/statistics.h"
#include "core/tea.h"
#include "core/warmup.h"
#include "display/texts.h"
#include "io/flow.h"
#include "io/keypad.h"
#include "io/outputs.h"
#include "io/rtc.h"
#include "io/sensors.h"
#include "io/temperature.h"
#include "io/timing.h"
#include "vitals/alarms.h"
#include "vitals/heating.h"
#include "vitals/water.h"
#include "rs232/link.h"
#include "core/scale.h"
#include "app/notice.h"

volatile uint8_t PORTA, PORTB, PORTC, PORTD, DDRA, DDRB, DDRC, DDRD, PINA, PINB = 255, PIND, TCNT0, TCCR0, TIMSK;
uint8_t *ee; int ee_writes_left = -1; uint16_t alarms; clock_time_t clock_now;
static bool boiler_wet = true, tank_wet = true, minute;
static uint16_t steam = 1200, coffee = 800;
void TIMER0_OVF_vect(void);
bool boiler_probe_wet(void) { return boiler_wet; }
bool tank_probe_wet(void) { return tank_wet; }
uint16_t temperature(uint8_t b) { return b == STEAM ? steam : coffee; }
void sensors_restart_coffee_probe_check(void) { }
bool link_confirm(uint8_t k) { return true; }
/* The serial link: events are kept, so the tests can look for them. */
static struct { uint8_t code, arg; uint16_t value, value2; } event_log[256];
static int events;
void link_event(uint8_t c, uint8_t a, uint16_t v, uint16_t w) { event_log[events++ & 255] = (typeof(event_log[0])){ c, a, v, w }; }
void link_setting_changed(uint8_t id, uint16_t v) { link_event(EVENT_SETTING, id, v, 0); }
void link_item_changed(uint8_t item) { (void)item; }
static int last_event(uint8_t code)       /* index in the log, -1 = none */
{
    for (int i = events - 1; i >= 0 && i > events - 256; i--) if (event_log[i & 255].code == code) return i & 255;
    return -1;
}
void rtc_set(uint8_t h, uint8_t m, uint8_t d) { clock_now.hour = h; clock_now.minute = m; clock_now.weekday = d; }
void rtc_poll(void) { }  void rtc_decode(void) { }  void rtc_set_default_time(void) { }
bool rtc_minute_changed(void) { bool m = minute; minute = false; return m; }
uint16_t rtc_read_word(uint8_t a) { return 0; }  void rtc_write_word(uint8_t a, uint16_t v) { }

static bool valve(void) { return relay_is_on(RELAY_TEA_VALVE); }
static bool heat(void)  { return relay_is_on(RELAY_STEAM_HEATER) || coffee_heater_is_on(); }
static long bad_with_valve, heated;
static bool    scale_feed;              /* a pretend scale: reports every 0.1 s */
static int16_t scale_reading;

static void run(double seconds)
{
    for (long ms = seconds * 1000; ms > 0; ms--) {
        TIMER0_OVF_vect();
        if (timing_tick_due()) {
            machine_tick(); water_tick(); heating_tick(); flow_tick(); brew_tick(); tea_tick(); drain_tick();
            menu_tick(); buttons_tick(); timing_blink_tick(); notice_tick();
            if (scale_feed) scale_receive(1, scale_reading);
            if (timing_second_due()) { water_second(); brew_second(); menu_second(); warmup_second(); }
        }
        machine_startup(); keypad_poll(); warmup_update(); drain_update(); menu_handle_fn(); menu_update(); machine_update();
        if (machine_started()) water_update();
        tea_update(); heating_update(); buttons_update(); brew_update(); outputs_commit();
        if (valve() && (heat() || relay_is_on(RELAY_PUMP | RELAY_FILL_VALVE | RELAY_BREW_VALVE))) bad_with_valve++;
        if (heat()) heated++;
    }
}
static void keys(uint8_t mask, double s) { PINB = ~mask; run(s); PINB = 255; run(0.2); }
#define K(n) (1 << ((n) - 1))
#define COMBO (K(KEY_FN) | K(KEY_DRAIN))
static void start_drain(void) { keys(COMBO, 5.5); run(5.5); }

static int failed;
#define CHECK(x) do { if (!(x)) { printf("    FAILED line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

static void t_normal(void)
{
    keys(COMBO, 5.5);  CHECK(drain_phase() == DRAIN_COUNTDOWN);  CHECK(!valve());
    run(4);  CHECK(!valve());   run(1.5);  CHECK(valve());
    run(5);  boiler_wet = false;
    run(170); CHECK(valve());   run(6);    CHECK(!valve());
    CHECK(drain_phase() == DRAIN_ENDED);   CHECK(bad_with_valve == 0);  CHECK(heated == 0);
    CHECK(machine_state() == STATE_STANDBY);
    run(600); CHECK(drain_phase() == DRAIN_ENDED); CHECK(!relay_is_on(RELAY_FILL_VALVE | RELAY_PUMP));
    keys(K(KEY_POWER), 0.15); run(60);
    CHECK(relay_is_on(RELAY_FILL_VALVE));  CHECK(heated == 0);
    boiler_wet = true; run(5); CHECK(heated > 0);
}
static void t_refill_timeout(void)
{
    start_drain(); boiler_wet = false; run(190);
    keys(K(KEY_POWER), 0.15); run(130);
    CHECK(alarm_active(ALARM_FILL_TIMEOUT)); CHECK(!relay_is_on(RELAY_PUMP)); CHECK(heated == 0);
    keys(K(KEY_FN) | K(KEY_POWER), 0.15); PINB = ~K(KEY_FN); run(0.2); keys(K(KEY_FN) | K(KEY_POWER), 0.15); run(0.5);
    CHECK(machine_state() == STATE_STANDBY);
    keys(K(KEY_POWER), 0.15); run(10); CHECK(relay_is_on(RELAY_FILL_VALVE)); CHECK(heated == 0);
}
static void t_any_key_stops(void)
{
    for (int k = 1; k <= 6; k++) {
        start_drain(); CHECK(valve()); run(3); boiler_wet = false; run(2);
        keys(K(k), 0.15); CHECK(!valve()); CHECK(machine_state() == STATE_STANDBY);
        boiler_wet = true; run(11);
    }
}
static void t_any_key_cancels(void)
{
    for (int k = 1; k <= 6; k++) {
        keys(COMBO, 5.5); run(3); keys(K(k), 0.15); run(15);
        CHECK(!valve()); CHECK(machine_state() == STATE_STANDBY);
    }
}
static void t_short_hold(void)  
{
    keys(COMBO, DRAIN_HOLD / 10. - 0.2); run(15); CHECK(!valve()); CHECK(drain_phase() == DRAIN_IDLE);
    keys(COMBO, DRAIN_HOLD / 10. + 0.3); CHECK(drain_phase() == DRAIN_COUNTDOWN);     /* just long enough */
    run(4.5); CHECK(!valve()); run(1); CHECK(valve());                                /* 5 s wait */
}
static void t_keys_stuck(void)  { PINB = ~COMBO; run(120); CHECK(!valve()); CHECK(drain_phase() == DRAIN_RELEASE); }
static void t_cold(void)        { steam = 990; start_drain(); CHECK(!valve()); }
static void t_not_when_on(void) { keys(K(KEY_POWER), 0.15); run(5); PINB = ~K(KEY_FN); run(0.2); start_drain();
    CHECK(!valve()); CHECK(drain_phase() == DRAIN_IDLE); CHECK(menu_edit_item() == EDIT_STEAM_TEMP); }
static void t_schedule(void)
{
    schedule.on_hour = clock_now.hour = 7; schedule.on_minute = clock_now.minute = 0;
    start_drain(); minute = true; run(5); CHECK(valve()); CHECK(machine_state() == STATE_STANDBY);
}
static void t_stuck_probe(void)
{
    start_drain(); run(181); CHECK(!valve()); CHECK(drain_phase() == DRAIN_PROBE_BAD);
    keys(K(KEY_POWER), 0.15); run(60); CHECK(machine_is_on()); CHECK(heated == 0);
}
static void t_still_locked(void) { keys(K(KEY_POWER), 0.15); run(60); CHECK(heated == 0); CHECK(alarm_active(ALARM_LEVEL_PROBE)); }
static void t_dry_unlocks(void)
{
    keys(K(KEY_POWER), 0.15); run(5); boiler_wet = false; run(5); CHECK(heated == 0);
    boiler_wet = true; run(5); CHECK(heated > 0);
}
static void t_heats(void)       { keys(K(KEY_POWER), 0.15); run(10); CHECK(heated > 0); }
/* A fault in either temperature probe stops both heaters, also the healthy one. */
static void t_probe_fault(void)
{
    steam = 1000; keys(K(KEY_POWER), 0.15); run(10); CHECK(heated > 0);
    alarm_set(ALARM_COFFEE_LOW); run(0.1); long h = heated; run(20); CHECK(heated == h);
    alarm_clear(ALARM_COFFEE_PROBE); run(10); CHECK(heated > h);
    alarm_set(ALARM_STEAM_HIGH); run(0.1); h = heated; run(20); CHECK(heated == h);
    alarm_clear(ALARM_STEAM_PROBE); run(10); CHECK(heated > h);
}
static void t_short_drain(void) { start_drain(); run(5); keys(K(2), 0.15); CHECK(!alarm_active(ALARM_LEVEL_PROBE)); }
static void t_power_cut(void)   { start_drain(); run(5); CHECK(valve()); }       /* process ends here */
static void t_after_cut(void)   { run(60); CHECK(!valve()); CHECK(machine_state() == STATE_STANDBY); t_still_locked(); }

static bool pouring(void) { return relay_is_on(RELAY_BREW_VALVE); }
static void t_fn_early(void)
{
    keys(K(KEY_POWER), 0.15); run(0.3); keys(K(KEY_FN), 0.15); run(20); CHECK(!pouring());
    keys(K(KEY_FN), 0.15); run(1); CHECK(pouring());        /* a new tap works */
}
static void t_fn_tank(void)
{
    keys(K(KEY_POWER), 0.15); run(10); tank_wet = false; run(10);
    keys(K(KEY_FN), 0.15); run(0.8); tank_wet = true; run(20); CHECK(!pouring());
}
static void t_switch_on(void)   { keys(K(KEY_POWER), 0.15); run(10); CHECK(machine_is_on()); }
static void t_is_standby(void)  { run(30); CHECK(machine_state() == STATE_STANDBY); CHECK(heated == 0); }
static void t_hold_no_menu(void){ PINB = ~COMBO; run(15); PINB = 255; run(1); CHECK(!menu_active()); }
static void t_menu_no_drain(void)
{
    keys(K(KEY_FN), 10.5); CHECK(menu_is_editing()); keys(COMBO, 5.5); run(8); CHECK(!valve()); CHECK(!drain_active());
}
static void t_probe_test(void)
{
    CHECK(machine_state() == STATE_PROBE_TEST);
    for (int k = 1; k <= 6; k++) keys(K(k), 0.2);
    keys(COMBO, 12); run(30);
    CHECK(machine_state() == STATE_PROBE_TEST); CHECK(heated == 0);
    CHECK(!relay_is_on(0xFF));
}
static void t_probe_pages(void)         /* each key turns the page once; the start-up keys do not */
{
    CHECK(settings.probe_sensitivity == PROBE_HIGH); CHECK(!machine_probe_test_levels());
    PINB = ~(K(4) | K(6)); run(3); CHECK(!machine_probe_test_levels()); PINB = 255; run(1); CHECK(!machine_probe_test_levels());
    for (int k = 1; k <= 6; k++) {
        PINB = ~K(k); run(3); CHECK(machine_probe_test_levels() == (k & 1)); PINB = 255; run(0.3);
        CHECK(machine_probe_test_levels() == (k & 1));
    }
    CHECK(!relay_is_on(0xFF)); CHECK(heated == 0);
}
/* ---- User menu --------------------------------------------------------- */
static void tap(int k, int times) { while (times--) keys(K(k), 0.15); }
static void open_user_menu(void)
{
    clock_now = (clock_time_t){ 0, 0, 9, 3, 1, 1, 1 };
    tap(KEY_POWER, 1); run(10); keys(K(KEY_FN), 5.5); CHECK(menu_is_teaching());
    tap(KEY_FN, 1); CHECK(menu_edit_item() == EDIT_START);
}
static void at_minute(int h, int m) { clock_now.hour = h; clock_now.minute = m; minute = true; run(1); }
static void leave_and_close(void)   { run(61); CHECK(!menu_active()); }

static void t_set_clock(void)
{
    open_user_menu(); tap(3, 1); tap(2, 3); tap(3, 1); tap(1, 1); tap(3, 1); tap(2, 5); tap(3, 1);
    CHECK(clock_now.hour == 12); CHECK(clock_now.minute == 59); CHECK(clock_now.weekday == 1);
    tap(2, 1); tap(3, 1); CHECK(settings.clock_format == 1);
}
static void t_off_only(void)            /* automatic off without automatic on */
{
    open_user_menu(); tap(3, 6); CHECK(menu_edit_item() == EDIT_OFF_HOUR);
    tap(1, 1); tap(3, 1); tap(2, 1); tap(3, 1); CHECK(menu_edit_item() == EDIT_COFFEE_TEMP);
    CHECK(schedule.on_hour == TIME_DISABLED); CHECK(schedule.off_hour == 23); CHECK(schedule.off_minute == 1);
    leave_and_close();
    at_minute(23, 0); CHECK(machine_is_on());  at_minute(23, 1); CHECK(!machine_is_on()); CHECK(!heat());
    at_minute(0, 0);  CHECK(!machine_is_on());
}
static void t_on_and_day_off(void)      /* on 01:00, closed on day 1 */
{
    open_user_menu(); tap(3, 5); tap(2, 2); tap(3, 2); CHECK(menu_edit_item() == EDIT_OFF_HOUR);
    tap(3, 1); CHECK(menu_edit_item() == EDIT_CLOSED_DAY); tap(2, 1); tap(3, 1);
    CHECK(schedule.on_hour == 1); CHECK(schedule.off_hour == TIME_DISABLED); CHECK(schedule.closed_day == 1);
    leave_and_close(); machine_power_off(); run(1);
    clock_now.weekday = 1; at_minute(1, 0); CHECK(!machine_is_on()); at_minute(1, 1);
    clock_now.weekday = 2; at_minute(1, 0); CHECK(machine_is_on());
}
static void t_schedule_erase(void)
{
    schedule = (schedule_t){ 1, 30, 2, 45, 3 };
    open_user_menu(); tap(3, 5); tap(1, 2); tap(3, 1);
    CHECK(schedule.on_hour == TIME_DISABLED); CHECK(schedule.on_minute == TIME_DISABLED);
    CHECK(menu_edit_item() == EDIT_OFF_HOUR); CHECK(schedule.off_hour == 2); CHECK(schedule.off_minute == 45);
    at_minute(100 % 24, 0); leave_and_close(); CHECK(machine_is_on());
}
static void t_off_time_in_menu(void)    /* the off time passes while the menu is open */
{
    schedule.off_hour = 10; schedule.off_minute = 0;
    open_user_menu(); tap(3, 1); at_minute(10, 0);
    CHECK(!machine_is_on()); CHECK(!heat()); tap(1, 1); tap(KEY_FN, 2); run(61);
    CHECK(!menu_active()); CHECK(!machine_is_on()); CHECK(!relay_is_on(0xFF));
}
static void t_walk_all(void)
{
    open_user_menu(); tap(3, 1);
    int seen_counters = 0, n = 0;
    while (menu_active() && n++ < 60) { seen_counters += menu_edit_item() >= EDIT_COUNTERS; tap(KEY_FN, 1); }
    CHECK(n == 19); CHECK(seen_counters == 8); CHECK(!pouring()); CHECK(!relay_is_on(RELAY_PUMP));
    run(3); CHECK(!pouring());                  /* the last FN tap starts no coffee */
}
static void t_fn_leaves(void)  { open_user_menu(); tap(KEY_FN, 1); CHECK(!menu_active()); run(5); CHECK(!pouring()); }
static void t_fn_while_teaching(void)
{
    uint16_t before = doses.dose[0];
    tap(KEY_POWER, 1); run(10); keys(K(KEY_FN), 5.5); tap(1, 1); run(3); CHECK(relay_is_on(RELAY_BREW_VALVE));
    tap(KEY_FN, 1); CHECK(!relay_is_on(RELAY_BREW_VALVE)); CHECK(!relay_is_on(RELAY_PUMP));
    CHECK(doses.dose[0] == before); CHECK(menu_edit_item() == EDIT_START);
}
static void t_counts(void)
{
    tap(KEY_POWER, 1); run(10); tap(2, 1); run(3); tap(2, 1); run(1); tap(KEY_TEA, 1); run(2); tap(KEY_TEA, 1); run(1);
    CHECK(counters.per_key[1] == 1); CHECK(counters.tea == 1); CHECK(counters.total_b == 1);
}
static void t_counts_kept(void) { CHECK(counters.per_key[1] == 1); CHECK(counters.tea == 1); CHECK(counters.total_b == 1); }

/* ---- Damaged hardware --------------------------------------------------- */
/* Two drains of 20 s with a probe stuck on water: together over 30 s. */
static void t_many_short_drains(void)
{
    start_drain(); run(20); tap(1, 1); CHECK(drain_phase() == DRAIN_ENDED); CHECK(!alarm_active(ALARM_LEVEL_PROBE));
    start_drain(); run(20); tap(1, 1); CHECK(drain_phase() == DRAIN_PROBE_BAD); CHECK(alarm_active(ALARM_LEVEL_PROBE));
}
/* A locked machine must stay locked after another, short drain. */
static void t_short_drain_keeps_lock(void)
{
    start_drain(); run(40); tap(1, 1); CHECK(alarm_active(ALARM_LEVEL_PROBE));
    start_drain(); run(5);  tap(1, 1); CHECK(alarm_active(ALARM_LEVEL_PROBE));
    tap(KEY_POWER, 1); run(60); CHECK(heated == 0);
}
static void t_damaged_lock(void) { CHECK(alarm_active(ALARM_LEVEL_PROBE)); tap(KEY_POWER, 1); run(60); CHECK(heated == 0); }
static void t_unlocked(void) { CHECK(!alarm_active(ALARM_LEVEL_PROBE)); steam = 1000; tap(KEY_POWER, 1); run(20); CHECK(heated > 0); }
static void t_lock_byte(void)           /* every value of the lock byte */
{
    int locked = 0;
    for (int v = 0; v < 256; v++) { ee[0x3F0] = v; locked += stored_probe_lock_read(); }
    CHECK(locked == 9); ee[0x3F0] = 0xFF; CHECK(!stored_probe_lock_read()); ee[0x3F0] = 0; CHECK(!stored_probe_lock_read());
}
static void t_quiet_repair(void)        /* display settings: no alarm, automatic on still works */
{
    CHECK(settings.coffee_display_offset == 100); CHECK(!alarm_active(ALARM_CORRUPT_DATA));
    schedule.on_hour = 7; schedule.on_minute = 0; clock_now.weekday = 1; at_minute(7, 0); CHECK(machine_is_on());
}
static void t_no_flow_teach(void)
{
    uint16_t before = doses.dose[0];
    tap(KEY_POWER, 1); run(10); keys(K(KEY_FN), 5.5); tap(1, 1); run(3); tap(1, 1); CHECK(doses.dose[0] == before);
}
static void pulses(int n) { while (n--) { PIND = 1 << 6; run(0.005); PIND = 0; run(0.005); } }
static void t_teach_result(void)        /* what the display says after teaching */
{
    uint16_t old = doses.dose[1];
    tap(KEY_POWER, 1); run(10); keys(K(KEY_FN), 3); CHECK(menu_is_teaching()); CHECK(teach_result == TEACH_NOTHING);
    tap(1, 1); CHECK(brew_running()); CHECK(teach_result == TEACH_NOTHING); pulses(123); tap(1, 1);
    CHECK(teach_result == TEACH_DOSE); CHECK(brew_active_key() == 1); CHECK(doses.dose[0] == 123);
    tap(2, 1); CHECK(teach_result == TEACH_NOTHING); run(2); tap(2, 1); CHECK(teach_result == TEACH_NO_FLOW); CHECK(doses.dose[1] == old);
    tap(KEY_TEA, 1); CHECK(teach_result == TEACH_NOTHING); run(7); tap(KEY_TEA, 1);
    CHECK(teach_result == TEACH_TIME); CHECK(doses.tea_seconds >= 7 && doses.tea_seconds <= 8);
    settings.prebrew = 1; settings.prebrew_on[0] = settings.prebrew_off[0] = 30;
    tap(1, 1); run(1); tap(1, 1); CHECK(teach_result == TEACH_NOT_STORED); CHECK(doses.dose[0] == 123);
    settings.prebrew = 0;
    tap(4, 1); pulses(1000); run(0.5); CHECK(!brew_running()); CHECK(teach_result == TEACH_DOSE); CHECK(doses.dose[3] == 1000);
    run(31); CHECK(!menu_active()); keys(K(KEY_FN), 3); CHECK(menu_is_teaching()); CHECK(teach_result == TEACH_NOTHING);
}
static void t_prebrew_stop(void)
{
    settings.prebrew = 1; tap(KEY_POWER, 1); run(10); PINB = ~K(1); run(0.15); PINB = 255; run(0.3);
    CHECK(brew_phase() == BREW_PREBREW); PINB = ~K(1); run(0.15); PINB = 255; CHECK(!relay_is_on(RELAY_PUMP));
}
static void check_loaded(int address, int bit)
{
    const limits_t *l = settings_limits();
    #define OK(x) do { if (!(x)) { printf("    byte %03x bit %d: %s\n", address, bit, #x); failed = 1; } } while (0)
    OK(settings.setpoint[COFFEE] >= l->coffee_min && settings.setpoint[COFFEE] <= l->coffee_max);
    OK(settings.setpoint[STEAM]  >= l->steam_min  && settings.setpoint[STEAM]  <= l->steam_max);
    OK(settings.pid_band >= l->band_min && settings.pid_band <= l->band_max);
    OK(settings.coffee_display_offset <= l->offset_max);
    for (int b = 0; b < 2; b++) OK(settings.kp[b] <= 999 && settings.ki[b] <= 999 && settings.kd[b] <= 999);
    for (int k = 0; k < 4; k++) OK(settings.prebrew_on[k] <= 50 && settings.prebrew_off[k] <= 50);
    for (int k = 0; k < 5; k++) OK(doses.dose[k] <= 1000);
    OK(doses.tea_seconds <= 200); OK(settings.probe_sensitivity <= 2); OK(settings.language <= 2);
    OK(settings.fill_start_delay_s >= 2 && settings.fill_start_delay_s <= 9);
    OK(settings.fill_stop_delay_s  >= 2 && settings.fill_stop_delay_s  <= 9);
    OK(schedule.on_hour <= 23 || schedule.on_hour == 100); OK(schedule.off_hour <= 23 || schedule.off_hour == 100);
    OK(schedule.closed_day <= 7); OK(settings.clock_format <= 1); OK(settings.one_heater_at_a_time <= 1);
}
static void no_copy(void) { memset(ee + 0x200, 0xFF, 0x100); }
static void t_every_bit(void)           /* every single wrong bit in the settings, without a second copy */
{
    no_copy();
    static uint8_t good[1024]; memcpy(good, ee, 1024); int found = 0, all = 0;
    for (int address = 2; address < 0x8D; address++) for (int bit = 0; bit < 8; bit++) {
        memcpy(ee, good, 1024); ee[address] ^= 1 << bit; alarms = 0; settings_load(); check_loaded(address, bit);
        all++; found += alarm_active(ALARM_CORRUPT_DATA);
    }
    printf("    %d of %d single wrong bits are noticed; the rest give another allowed value\n", found, all);
}
static void t_random_eeprom(void)
{
    srand(1);
    for (int n = 0; n < 20000; n++) {
        no_copy();
        for (int i = 2; i < 0x8D; i++) ee[i] = rand() >> 5;
        alarms = 0; settings_load(); check_loaded(0, 0); CHECK(alarm_active(ALARM_CORRUPT_DATA));
    }
}
/* ---- Second copy of the settings ---- */
#define KEPT(a) ((a) >= 2 && (a) < 0x77 && !((a) >= 0x59 && (a) < 0x5D))      /* not the counters */
static bool same_settings(const uint8_t *good)
{
    settings_t s; memcpy(&s, good + 2, sizeof s);
    s.shots_since_service = settings.shots_since_service;
    if (memcmp(&s, &settings, sizeof s) || memcmp(good + 0x5D, &doses, sizeof doses) || memcmp(good + 0x72, &schedule, sizeof schedule)) return false;
    for (int a = 2; a < 0x77; a++) if (KEPT(a) && ee[a] != good[a]) return false;
    return !alarm_active(ALARM_CORRUPT_DATA);
}
static void own_settings(void)          /* values that differ from the factory settings */
{
    settings.setpoint[COFFEE] = 937; settings_save_field(&settings.setpoint[COFFEE], 2);
    settings.setpoint[STEAM] = 1243; settings_save_field(&settings.setpoint[STEAM], 2);
    doses.dose[1] = 187; settings_save_field(&doses.dose[1], 2);
    schedule.on_hour = 7; schedule.on_minute = 15; settings_save_field(&schedule.on_hour, 2);
}
static void t_copy_every_bit(void)
{
    static uint8_t good[1024]; own_settings(); memcpy(good, ee, 1024); int all = 0;
    for (int a = 1; a < 1024; a++) for (int bit = 0; bit < 8; bit++) {
        if (a >= 0x59 && a < 0x5D) continue;            /* counter: has no copy */
        memcpy(ee, good, 1024); if (a > 1) ee[1] = 0xA4;
        ee[a] ^= 1 << bit; alarms = 0; settings_load(); all++;
        if (!same_settings(good)) { printf("    address %x bit %d\n", a, bit); failed = 1; return; }
        bool copied = ee[0x280] == good[0x280] && ee[0x281] == good[0x281];
        for (int i = 2; i < 0x77; i++) if (KEPT(i) && ee[0x200 + i] != good[0x200 + i]) copied = false;
        if (!copied) { printf("    copy not repaired, address %x\n", a); failed = 1; return; }
    }
    printf("    %d single wrong bits: all settings kept, no alarm\n", all);
}
static void t_copy_heavy_damage(void)
{
    static uint8_t good[1024]; own_settings(); memcpy(good, ee, 1024); srand(2);
    for (int n = 0; n < 20000; n++) {
        memcpy(ee, good, 1024); ee[1] = 0xA4;
        int base = n & 1 ? 0x200 : 0, first = 2 + rand() % 0x75, last = first + rand() % (0x77 - first), fill = rand() % 3;
        if (n & 1 && n & 2) { first = 0; last = 0xFF; }                     /* whole copy */
        for (int a = first; a <= last; a++) if (base || KEPT(a)) ee[base + a] = fill == 0 ? 0 : fill == 1 ? 255 : rand() >> 5;
        alarms = 0; settings_load();
        if (!same_settings(good)) { printf("    run %d\n", n); failed = 1; return; }
    }
}
static void t_copy_power_cut(void)      /* power cut after every single byte written */
{
    static uint8_t before[1024], after[1024]; own_settings(); memcpy(before, ee, 1024);
    int cut, old = 0, new = 0;
    for (int kind = 0; kind < 3; kind++) for (cut = 0; ; cut++) {
        memcpy(ee, before, 1024); ee[1] = 0xA4; alarms = 0; settings_load();
        ee_writes_left = cut;
        if (kind == 0) { settings.setpoint[STEAM] = 1000; settings_save_field(&settings.setpoint[STEAM], 2); }
        if (kind == 1) { schedule.on_hour = 9; schedule.on_minute = 40; settings_save_field(&schedule.on_hour, 2); }
        if (kind == 2) { memset(settings.name, 'X', 16); settings_save_field(settings.name, 16); }
        bool finished = ee_writes_left > 0; ee_writes_left = -1;
        memcpy(after, before, 1024);
        if (kind == 0) { after[0x36] = 1000 & 255; after[0x37] = 1000 >> 8; }
        if (kind == 1) { after[0x72] = 9; after[0x73] = 40; }
        if (kind == 2) memset(after + 6, 'X', 16);
        alarms = 0; settings_load();
        bool is_old = same_settings(before), is_new = same_settings(after);
        CHECK(is_old != is_new); old += is_old; new += is_new;
        if (finished) { CHECK(is_new); break; }
    }
    printf("    %d cuts: %d times the old setting, %d times the new one, never a mix\n", old + new, old, new);
    /* and during the very first copy, after 1.16 */
    for (cut = 0; cut < 200; cut++) {
        memcpy(ee, before, 1024); no_copy(); ee[1] = 4;
        ee_writes_left = cut; settings_load(); stored_state_write(4); ee_writes_left = -1;
        alarms = 0; settings_load(); CHECK(same_settings(before));
    }
}
static void t_copy_after_116(void)      /* 1.16 was used in between: its settings count */
{
    CHECK(ee[1] == (0xA0 | STATE_STANDBY)); CHECK(settings.setpoint[STEAM] == 1100); CHECK(doses.dose[0] == 99);
    CHECK(ee[0x236] == (1100 & 255) && ee[0x237] == 1100 >> 8);
    ee[0x36] ^= 1; alarms = 0; settings_load(); CHECK(settings.setpoint[STEAM] == 1100);   /* protected from now on */
}
static void t_copy_kept_in_use(void)    /* normal use: menu change, taught dose, drinks */
{
    static uint8_t now[1024]; tap(KEY_POWER, 5); tap(1, 3); tap(1, 1);
    settings_change_unit(true); settings_save_field(&settings.fahrenheit, 1); memcpy(now, ee, 1024);
    uint32_t shots = settings.shots_since_service; printf("    drinks counted: %lu\n", (unsigned long)shots); CHECK(shots > 0);
    memset(ee + 0x20, 0xFF, 0x30); alarms = 0; settings_load(); CHECK(same_settings(now)); CHECK(settings.fahrenheit == 1);
    CHECK(settings.shots_since_service == shots);
    ee[0x234] ^= 8; settings.kp[0] = 77; settings_save_field(&settings.kp[0], 2); memcpy(now, ee, 1024);     /* copy damaged meanwhile */
    ee[0x34] ^= 8; alarms = 0; settings_load(); CHECK(same_settings(now)); CHECK(settings.kp[0] == 77);
}
/* ---- Keys ---- */
/* Key b goes down `gap` s after key a; both down for `both` s; then one is released first. */
static void two_keys(int a, int b, double gap, double both, int first_up)
{
    PINB = ~K(a); run(gap); PINB = ~(K(a) | K(b)); run(both);
    if (first_up) { PINB = ~(K(a) | K(b)) | K(first_up); run(0.08); }
    PINB = 255; run(0.3);
}
static bool wet(void) { return relay_is_on(RELAY_BREW_VALVE | RELAY_TEA_VALVE | RELAY_PUMP); }
static void ready_again(void)
{
    if (menu_active()) { run(61); }
    if (brew_running()) tap(1, 1);
    if (tea_running()) tap(KEY_TEA, 1);
    run(1.5);
    if (!machine_is_on()) { tap(KEY_POWER, 1); }
    run(8); CHECK(machine_is_on()); CHECK(!wet()); CHECK(!menu_active());
}
static const int other[5] = { 1, 2, 3, 4, 6 };
static void t_combinations(void)        /* all FN combinations, every order and timing */
{
    int n = 0; ready_again();
    for (int i = 0; i < 5; i++) for (int fn_first = 0; fn_first < 2; fn_first++) for (int up = 0; up < 3; up++)
        for (int g = 0; g < 9; g++) for (int h = 0; h < 4; h++) {
            static const double gaps[9] = { 0, 0.01, 0.02, 0.04, 0.08, 0.15, 0.25, 0.35, 1.0 }, both[4] = { 0.09, 0.15, 0.3, 0.8 };
            int k = other[i]; double gap = gaps[g];
            uint8_t scale_before = weights.scale_on;
            if (gap > 0.4 && !fn_first) continue;
            two_keys(fn_first ? KEY_FN : k, fn_first ? k : KEY_FN, gap, both[h], up == 0 ? 0 : up == 1 ? KEY_FN : k); n++;
            bool ok = k == KEY_POWER ? !machine_is_on() && !wet()
                    : k == 1 ? brew_phase() >= BREW_CLEAN_ON && !tea_running()
                    : k == 4 ? (FN4_SCALE ? weights.scale_on != scale_before && !menu_active() : menu_edit_item() == EDIT_PREBREW) && !wet()
                    : menu_is_editing() && !wet() && menu_edit_item() == (k == 2 ? EDIT_COFFEE_TEMP : EDIT_STEAM_TEMP);
            if (!ok) { printf("    key %d fn_first %d gap %.2f both %.2f up %d\n", k, fn_first, gap, both[h], up); failed = 1; }
            ready_again();
        }
    printf("    %d combinations\n", n);
}
static void t_fn_late(void)             /* FN over 400 ms later: a separate press, stops the coffee */
{
    ready_again(); PINB = ~K(1); run(0.55); CHECK(pouring()); PINB = ~(K(1) | K(KEY_FN)); run(0.15);
    CHECK(!pouring()); CHECK(machine_is_on()); PINB = 255; run(3); CHECK(!wet()); CHECK(machine_is_on()); CHECK(!menu_active());
}
static void t_single_keys(void)
{
    for (int i = 0; i < 5; i++) for (int ms = 80; ms <= 1000; ms += 40) {
        int k = other[i]; ready_again(); PINB = ~K(k); run(ms < 380 ? ms / 1000. : 0.38);
        CHECK(!wet()); if (ms > 380) { run(0.12); CHECK(k == KEY_TEA ? valve() : pouring()); run((ms - 380) / 1000.); }
        PINB = 255; run(0.1); CHECK(k == KEY_TEA ? valve() && !pouring() : pouring() && !valve() && brew_active_key() == k);
    }
    for (int ms = 80; ms <= 2300; ms += 100) { ready_again(); keys(K(KEY_FN), ms / 1000.); CHECK(pouring()); CHECK(brew_active_key() == KEY_FN); }
}
static void t_two_drinks(void)          /* two drink keys together: only the first */
{
    for (int i = 0; i < 5; i++) for (int j = 0; j < 5; j++) if (i != j) for (int g = 0; g < 4; g++) for (int up = 0; up < 2; up++) {
        ready_again(); two_keys(other[i], other[j], 0.03 + g * 0.08, 0.15, up ? other[i] : other[j]);
        CHECK(other[i] == KEY_TEA ? valve() && !pouring() : pouring() && !valve() && brew_active_key() == other[i]);
    }
}
static void t_off_in_drink(void)        /* FN + power during a drink stops it, machine stays on */
{
    for (int tea = 0; tea < 3; tea++) for (int fn_first = 0; fn_first < 2; fn_first++) for (int up = 0; up < 3; up++) for (int g = 0; g < 6; g++) {
        static const double gaps[6] = { 0, 0.02, 0.06, 0.12, 0.2, 0.35 };
        ready_again(); if (tea != 1) { tap(1, 1); run(1); } if (tea) { tap(KEY_TEA, 1); run(1); } CHECK(wet());
        two_keys(fn_first ? KEY_FN : KEY_POWER, fn_first ? KEY_POWER : KEY_FN, gaps[g], 0.12, up == 0 ? 0 : up == 1 ? KEY_FN : KEY_POWER);
        run(1); if (wet() || !machine_is_on()) { printf("    tea %d fn_first %d up %d gap %.2f wet %d on %d\n", tea, fn_first, up, gaps[g], wet(), machine_is_on()); failed = 1; }
    }
}
static void t_stop_at_once(void)
{
    for (int k = 1; k <= 5; k++) { ready_again(); tap(1, 1); run(1); PINB = ~K(k); run(0.09); CHECK(!pouring()); run(1); PINB = 255; run(1); CHECK(!wet()); }
    ready_again(); tap(KEY_TEA, 1); run(1); PINB = ~K(6); run(0.09); CHECK(!valve()); PINB = 255; run(1); CHECK(!wet());
}
static void t_off_twice(void)
{
    for (int g = 0; g < 5; g++) for (int f = 0; f < 2; f++) {
        ready_again(); for (int n = 0; n < 3; n++) { two_keys(f ? KEY_FN : KEY_POWER, f ? KEY_POWER : KEY_FN, g * 0.05, 0.1, g % 3 == 0 ? 0 : KEY_FN); CHECK(!machine_is_on()); }
        run(12); CHECK(!machine_is_on()); CHECK(!menu_active());
    }
}
static void t_hold_times(void)
{
    ready_again(); PINB = ~K(KEY_FN); run(2.4); CHECK(!menu_active()); run(0.3); CHECK(menu_is_teaching()); PINB = 255; run(1); CHECK(!wet()); run(31);
    keys(K(KEY_FN) | K(KEY_POWER), 0.15); CHECK(!machine_is_on()); run(1);
    PINB = ~K(KEY_FN); run(4.8); CHECK(!menu_active()); run(0.5); CHECK(menu_is_editing()); PINB = 255; run(1); run(61);
}
static void t_stuck_keys(void)          /* one key stuck: the others must keep working */
{
    ready_again(); tap(KEY_POWER, 1); run(1); if (brew_running()) tap(1, 1); run(2);
    PINB = ~K(KEY_FN); run(45); CHECK(!wet());
    PINB = ~(K(KEY_FN) | K(1)); run(0.15); PINB = ~K(KEY_FN); run(0.5); CHECK(pouring());
    PINB = ~(K(KEY_FN) | K(1)); run(0.15); PINB = ~K(KEY_FN); run(2); CHECK(!pouring());
    PINB = 255; run(2); CHECK(!wet());
    PINB = ~K(2); run(3); CHECK(pouring());                      /* key 2 stuck: one coffee */
    PINB = ~(K(2) | K(1)); run(0.15); PINB = ~K(2); run(2); CHECK(!pouring());
    PINB = ~(K(2) | K(KEY_TEA)); run(0.15); PINB = ~K(2); run(0.5); CHECK(valve());
    PINB = ~(K(2) | K(KEY_TEA)); run(0.15); PINB = ~K(2); run(0.5); CHECK(!valve());
    PINB = ~(K(2) | K(KEY_FN)); run(0.15); PINB = ~(K(2) | K(KEY_FN) | K(KEY_POWER)); run(0.15); PINB = ~K(2); run(0.5); CHECK(!machine_is_on());
}
static void t_bad_contact(void)         /* contact drops out for 15 ms while a key is held */
{
    for (int at = 60; at < 300; at += 7) {
        ready_again(); PINB = ~K(1); run(at / 1000.); PINB = 255; run(0.015); PINB = ~K(1); run(0.38 - at / 1000. > 0 ? 0.3 - at / 1000. : 0);
        PINB = 255; run(1); CHECK(pouring());
    }
}
/* ---- Warming up ---- */
static void t_ready_light(void)
{
    coffee = 300; tap(KEY_POWER, 1); run(10); CHECK(!heating_coffee_ready());
    coffee = 909; run(2); CHECK(!heating_coffee_ready());  coffee = 931; run(2); CHECK(!heating_coffee_ready());
    coffee = 910; run(1); CHECK(heating_coffee_ready());   coffee = 850; run(5); CHECK(heating_coffee_ready());   /* stays lit after a drink */
    settings_change_unit(true); tap(1, 0); two_keys(KEY_FN, KEY_POWER, 0.1, 0.2, 0); CHECK(!machine_is_on()); CHECK(!heating_coffee_ready());
    tap(KEY_POWER, 1); coffee = 1957; run(5); CHECK(!heating_coffee_ready()); coffee = 1958; run(1); CHECK(heating_coffee_ready());
}
static void t_warmup(void)
{
    coffee = 799; tap(KEY_POWER, 1); run(60); CHECK(!warmup_shown()); tap(KEY_FN, 1); run(1); tap(KEY_FN, 1);     /* a coffee while heating up */
    coffee = 915; run(0.2); CHECK(warmup_shown()); CHECK(warmup_seconds_left() >= 299);
    run(150); CHECK(warmup_seconds_left() >= 148 && warmup_seconds_left() <= 151); coffee = 850; run(148); CHECK(warmup_seconds_left() > 0);
    run(4); CHECK(warmup_shown() && warmup_seconds_left() == 0); coffee = 920; run(600); CHECK(warmup_shown());
    long h = heated; coffee = 500; run(5); CHECK(heated > h);
    tap(1, 1); CHECK(!warmup_shown()); CHECK(pouring()); tap(1, 1); run(700); CHECK(!warmup_shown());              /* the key still works */
}
static void t_warmup_keys(void)         /* every key removes it at once; off resets it */
{
    for (int k = 1; k <= 6; k++) {
        if (machine_is_on()) machine_power_off();
        run(1); coffee = 400; tap(KEY_POWER, 1); run(5); coffee = 920; run(20); CHECK(warmup_shown());
        PINB = ~K(k); run(0.09); CHECK(!warmup_shown()); PINB = 255; run(1); if (brew_running()) tap(1, 1); if (tea_running()) tap(KEY_TEA, 1); run(2);
    }
    machine_power_off(); coffee = 400; tap(KEY_POWER, 1); run(5); coffee = 920; run(20); two_keys(KEY_POWER, KEY_FN, 0.05, 0.15, 0); CHECK(!machine_is_on()); CHECK(!warmup_shown());
    tap(KEY_POWER, 1); run(20); CHECK(heating_coffee_ready()); CHECK(!warmup_shown());                             /* still warm: no timer */
    machine_power_off(); coffee = 800; tap(KEY_POWER, 1); run(5); coffee = 920; run(5); CHECK(!warmup_shown());
}
static void t_formula(void)             /* IEC 60751: resistance -> temperature */
{
    static const struct { double ohm, celsius; } norm[] = {      /* standard PT1000 table */
        { 1077.94, 20 }, { 1232.42, 60 }, { 1308.97, 80 }, { 1347.07, 90 }, { 1385.06, 100 },
        { 1422.93, 110 }, { 1460.68, 120 }, { 1498.32, 130 }, { 1573.25, 150 } };
    double c = 86584.58, d = -1269.907;                         /* circuit, see docs */
    for (int i = 0; i < 9; i++) for (int b = 0; b < 2; b++) {
        double reading = c * norm[i].ohm / (norm[i].ohm + 62000) + d;
        int low = temperature_from_reading(b, (int)reading), high = temperature_from_reading(b, (int)reading + 1);
        CHECK(low <= norm[i].celsius * 10 + 1 && high >= norm[i].celsius * 10 - 1); CHECK(high - low <= 3);
    }
    for (int n = 1; n <= 885; n++) CHECK(temperature_from_reading(COFFEE, n) >= temperature_from_reading(COFFEE, n - 1));
    CHECK(temperature_from_reading(STEAM, 33) == 0);
}

static void t_texts(void)
{
    for (int l = 0; l < LANG_COUNT; l++) for (int t = 0; t < T_COUNT; t++) {
        const char *s = text_get(l, t); int n = 0;
        while (n < 17 && s[n]) { CHECK(s[n] >= 32 && s[n] < 127); n++; }
        if (n == 0 || n > 16) { printf("    text %d language %d has length %d\n", t, l, n); failed = 1; }
    }
}


/* ---- Brew by weight (docs/link-protocol.md) ---- */
/* Flowmeter pulses, 40 per second, and the cup gets heavier: at 0.3 g per
 * pulse 1.2 g per 0.1 s, below the 2.0 g of a bump.                         */
static void pour(int n, int tenths_per_pulse)
{
    while (n--) { scale_reading += tenths_per_pulse; PIND = 1 << 6; run(0.0125); PIND = 0; run(0.0125); }
}
static void on_with_scale(void) { scale_feed = true; scale_reading = 3000; tap(KEY_POWER, 1); run(10); }
static void teach(int key, int n, int tenths_per_pulse)
{
    keys(K(KEY_FN), 3); CHECK(menu_is_teaching());
    tap(key, 1); CHECK(brew_running()); pour(n, tenths_per_pulse); tap(key, 1); CHECK(!brew_running());
    run(31); CHECK(!menu_active());
}
static void t_volume_key(void)          /* no weight taught: exactly as before, scale or not */
{
    on_with_scale(); CHECK(scale_live());
    tap(1, 1); CHECK(pouring()); CHECK(brew_limit() == LIMIT_VOLUME);
    pour(109, 3); run(0.2); CHECK(pouring()); pour(2, 3); run(0.2);
    CHECK(!pouring()); CHECK(brew_end_reason() == END_VOLUME); CHECK(question_key() == 0);
}
static void t_teach_scale(void)         /* with a scale: volume and weight; without: weight cleared */
{
    on_with_scale();
    teach(1, 150, 2);                   /* 150 pulses, 30.0 g */
    CHECK(doses.dose[0] == 150); CHECK(weights.weight[0] >= 290 && weights.weight[0] <= 300);
    int i = last_event(EVENT_SETTING); CHECK(i >= 0 && event_log[i].arg == SETTING_WEIGHT && event_log[i].value == weights.weight[0]);
    scale_feed = false; run(1); CHECK(!scale_live());
    teach(1, 140, 2);
    CHECK(doses.dose[0] == 140); CHECK(weights.weight[0] == 0);
    scale_feed = true; run(1); teach(2, 100, 0);       /* scale live but nothing in the cup */
    CHECK(doses.dose[1] == 100); CHECK(weights.weight[1] == 0);
}
static void t_weight_shot(void)         /* stops when the taught weight is passed, not at the volume */
{
    on_with_scale(); doses.dose[0] = 200; weights.weight[0] = 360;
    tap(1, 1); CHECK(brew_limit() == LIMIT_WEIGHT); CHECK(brew_target_weight() == 360);
    pour(100, 3); run(0.3); CHECK(pouring());           /* 30.0 g */
    pour(25, 3); run(0.3);                              /* 37.5 g: passed */
    CHECK(!pouring()); CHECK(brew_end_reason() == END_WEIGHT); CHECK(notice_shown() == NOTICE_NONE);
    int i = last_event(EVENT_SHOT_END); CHECK(i >= 0 && event_log[i].arg == END_WEIGHT && event_log[i].value2 >= 360);
}
static void t_no_scale(void)            /* a weight key without a live scale asks first */
{
    tap(KEY_POWER, 1); run(10); weights.weight[0] = 360; CHECK(!scale_live());
    tap(1, 1); CHECK(!pouring()); CHECK(question_key() == 1);
    tap(1, 1); CHECK(pouring()); CHECK(question_key() == 0); CHECK(brew_limit() == LIMIT_VOLUME);
    pour(110, 0); run(0.3); CHECK(!pouring()); CHECK(brew_end_reason() == END_VOLUME);
    tap(1, 1); CHECK(question_key() == 1); tap(2, 1); CHECK(question_key() == 0); CHECK(pouring());   /* other key: its own job */
    CHECK(brew_active_key() == 2); tap(2, 1); run(1);
    tap(1, 1); CHECK(question_key() == 1); run(NO_SCALE_QUESTION_S + 0.5); CHECK(question_key() == 0); CHECK(!pouring());
    weights.scale_on = 0; tap(1, 1); CHECK(pouring()); CHECK(question_key() == 0);    /* scale off: no question */
}
static void t_scale_lost(void)          /* lost halfway: on to the volume; lost after it: stop at once */
{
    on_with_scale(); doses.dose[0] = 200; weights.weight[0] = 600;
    tap(1, 1); pour(100, 2); scale_feed = false; run(0.7); CHECK(pouring()); CHECK(brew_limit() == LIMIT_VOLUME_SCALE_LOST);
    pour(98, 0); run(0.2); CHECK(pouring()); pour(3, 0); run(0.2); CHECK(!pouring()); CHECK(brew_end_reason() == END_VOLUME);
    scale_feed = true; run(1);
    tap(1, 1); pour(210, 1); CHECK(pouring()); scale_feed = false; run(0.7); CHECK(!pouring()); CHECK(brew_end_reason() == END_VOLUME);
}
static void t_bumps(void)               /* a cup put down or lifted: the weight in the cup doesn't jump */
{
    on_with_scale(); doses.dose[0] = 300; weights.weight[0] = 360;
    tap(1, 1); pour(50, 2); int16_t before = scale_in_cup();
    scale_reading += 2500; run(0.3); CHECK(pouring()); CHECK(scale_in_cup() == before);
    scale_reading -= 2500; run(0.3); CHECK(pouring()); CHECK(scale_in_cup() == before);
    pour(140, 2); run(0.3); CHECK(!pouring()); CHECK(brew_end_reason() == END_WEIGHT);
}
static void t_backup(void)              /* the weight never rises: stops at 120 % of the volume */
{
    on_with_scale(); doses.dose[0] = 200; weights.weight[0] = 360;
    tap(1, 1); pour(239, 0); run(0.2); CHECK(pouring()); pour(2, 0); run(0.2);
    CHECK(!pouring()); CHECK(brew_end_reason() == END_BACKUP); CHECK(notice_shown() == NOTICE_STOPPED_VOLUME);
    run(3.2); CHECK(notice_shown() == NOTICE_NONE);
    weights.backup_percent = 150; tap(1, 1); pour(299, 0); run(0.2); CHECK(pouring()); pour(2, 0); run(0.2);
    CHECK(brew_end_reason() == END_BACKUP);
}
static void t_weight_stops(void)        /* keys, the module and switching off stop a weight shot */
{
    on_with_scale(); doses.dose[0] = 300; weights.weight[0] = 600;
    tap(1, 1); pour(20, 2); tap(2, 1); CHECK(!pouring()); CHECK(brew_end_reason() == END_KEY); run(1);
    tap(1, 1); pour(20, 2); brew_stop_by_module(); run(0.2); CHECK(!pouring()); CHECK(brew_end_reason() == END_MODULE); run(1);
    tap(1, 1); pour(20, 2); two_keys(KEY_FN, KEY_POWER, 0.1, 0.2, 0); run(0.5);
    CHECK(!pouring()); CHECK(!brew_running());
}
static void t_fn4(void)                 /* FN + 4 switches the scale, remembered */
{
    tap(KEY_POWER, 1); run(10); CHECK(weights.scale_on == 1);
    two_keys(KEY_FN, 4, 0.1, 0.2, 0); CHECK(weights.scale_on == 0); CHECK(notice_shown() == NOTICE_SCALE_OFF);
    CHECK(!menu_active()); run(2.2); CHECK(notice_shown() == NOTICE_NONE);
}
static void t_fn4_kept(void) { CHECK(weights.scale_on == 0); }
static void t_text(void)                /* module text: a key only removes it; limits */
{
    static const uint8_t hello[] = "Hello\x01world";
    tap(KEY_POWER, 1); run(10);
    CHECK(text_set(TEXT_WHOLE, 10, hello, 11) == TEXT_FITTED); CHECK(text_visible() == TEXT_WHOLE);   /* \x01: changed to fit */
    CHECK(text_chars()[5] == ' ');
    tap(1, 1); CHECK(text_visible() == TEXT_NONE); CHECK(!pouring());                  /* only removed */
    CHECK(text_set(TEXT_TURNS, 60, hello, 5) == TEXT_REFUSED);                          /* no new text for 60 s */
    run(59); CHECK(text_set(TEXT_TURNS, 60, hello, 5) == TEXT_REFUSED);
    run(1.5); tap(1, 1); CHECK(pouring());
    CHECK(text_set(TEXT_TURNS, 60, hello, 5) == TEXT_SHOWN); tap(1, 1); CHECK(!pouring()); CHECK(text_visible() == TEXT_NONE);  /* stops the drink */
    run(61);
    CHECK(text_set(TEXT_WHOLE, 600, hello, 5) == TEXT_FITTED); run(29.5); CHECK(text_visible()); run(1); CHECK(!text_visible());  /* at most 30 s */
    keys(K(KEY_FN), 3); CHECK(menu_is_teaching());
    CHECK(text_set(TEXT_TURNS, 5, hello, 5) == TEXT_SHOWN); CHECK(!text_visible());   /* menus hide it */
    CHECK(text_set(TEXT_TURNS, 0, hello, 40) == TEXT_FITTED);
    int i = last_event(EVENT_TEXT_GONE); CHECK(i >= 0 && event_log[i].arg == TEXT_GONE_REPLACED);
}
static void t_reteach(void)             /* a new teach replaces the dose, its limit and its weight */
{
    on_with_scale();
    doses.dose[0] = 999; weights.taught[0] = 999; weights.weight[0] = 800;        /* as changed by a module */
    scale_feed = false; run(1); teach(1, 120, 2);
    CHECK(doses.dose[0] == 120); CHECK(weights.taught[0] == 120); CHECK(weights.weight[0] == 0);
    scale_feed = true; run(1); teach(1, 130, 2);
    CHECK(doses.dose[0] == 130); CHECK(weights.taught[0] == 130); CHECK(weights.weight[0] >= 250);
    CHECK(ee[0x5D] == 130 && ee[0x5E] == 0);                          /* stored, not only in RAM */
    CHECK(ee[0x30A] == 130 && ee[0x30B] == 0);
}
static void t_weights_damaged(void) { CHECK(weights.weight[0] == 0 && weights.scale_on == 1 && weights.backup_percent == 120); CHECK(!alarm_active(ALARM_CORRUPT_DATA)); }

static int total, bad;
static void boot(const char *name, void (*test)(void), uint8_t held)
{
    fflush(stdout);
    if (fork() == 0) { PINB = ~held; run(3.8); PINB = 255; run(0.5); test(); fflush(stdout); _exit(failed); }
    int status; wait(&status); total++; bad += status != 0;
    printf("%s  %s\n", status ? "FAIL" : "ok  ", name);
}
static void fresh(void) { memset(ee, 255, 1024); settings_factory_reset(); ee[1] = STATE_STANDBY; }

int main(void)
{
    ee = mmap(0, 1024, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    fresh(); boot("full drain, refill, no heat until full", t_normal, 0);
    fresh(); boot("refill takes over 120 s: alarm, no heat, retry works", t_refill_timeout, 0);
    fresh(); boot("any key stops the drain", t_any_key_stops, 0);
    fresh(); boot("any key cancels the countdown", t_any_key_cancels, 0);
    fresh(); boot("keys held too short: nothing", t_short_hold, 0);
    fresh(); boot("keys stay pressed: valve stays closed", t_keys_stuck, 0);
    fresh(); boot("boiler below 100 C: refused", t_cold, 0);
    fresh(); boot("machine on: refused", t_not_when_on, 0);
    fresh(); boot("clock schedule cannot switch on during a drain", t_schedule, 0);
    fresh(); boot("short drain does not lock", t_short_drain, 0);
    fresh(); boot("probe stuck on water: heating blocked", t_stuck_probe, 0);
             boot("  still blocked after a power cut", t_still_locked, 0);
             boot("  released once the probe reads dry", t_dry_unlocks, 0);
             boot("  stays released", t_heats, 0);
    fresh(); boot("power cut during a drain", t_power_cut, 0);
             boot("  restart: valve closed, standby, heating blocked", t_after_cut, 0);
             boot("  keys 2+5 at switch-on clear the lock", t_heats, K(2) | K(5));
    fresh(); boot("keys held on: no technician menu behind the drain", t_hold_no_menu, 0);
    fresh(); boot("no drain from inside the technician menu", t_menu_no_drain, 0);
    fresh(); boot("FN tap right after switching on is ignored", t_fn_early, 0);
    fresh(); boot("FN tap with an empty tank is ignored", t_fn_tank, 0);
    fresh(); boot("switch on ...", t_switch_on, 0);
             boot("  ... power cut: stays in standby", t_is_standby, 0);
    fresh(); boot("a temperature probe fault stops both heaters", t_probe_fault, 0);
    fresh(); boot("probe test: no output ever switches on", t_probe_test, K(4) | K(6));
    fresh(); ee[2] = PROBE_HIGH; boot("probe test: a key shows the other screen", t_probe_pages, K(4) | K(6));
    fresh(); boot("user menu: set the clock", t_set_clock, 0);
    fresh(); boot("user menu: automatic off alone", t_off_only, 0);
    fresh(); boot("user menu: automatic on with a day off", t_on_and_day_off, 0);
    fresh(); boot("user menu: erasing the on time keeps the off time", t_schedule_erase, 0);
    fresh(); boot("user menu: off time passes with the menu open", t_off_time_in_menu, 0);
    fresh(); boot("user menu: FN through all items, no coffee after", t_walk_all, 0);
    fresh(); boot("user menu: FN leaves the first screen", t_fn_leaves, 0);
    fresh(); boot("FN while teaching stops the shot, dose unchanged", t_fn_while_teaching, 0);
    fresh(); boot("counters: one shot, one hot water ...", t_counts, 0);
             boot("  ... still there after a power cut", t_counts_kept, 0);
    fresh(); boot("several short drains count together", t_many_short_drains, 0);
    fresh(); boot("a short drain does not remove an earlier lock", t_short_drain_keeps_lock, 0);
    fresh(); ee[0x3F0] = 0xA1; boot("lock byte with one wrong bit is still locked", t_damaged_lock, 0);
    fresh(); ee[0x3F0] = 0x3C; boot("other data in the lock byte does not block", t_unlocked, 0);
    fresh(); boot("lock byte: all 256 values", t_lock_byte, 0);
    fresh(); ee[0x4B] = 0xFF; ee[0x4C] = 0xFF; ee[0x49] = 9; no_copy(); boot("damaged display settings: no alarm", t_quiet_repair, 0);
    fresh(); boot("teaching without flow does not store a dose of 0", t_no_flow_teach, 0);
    fresh(); boot("teaching: result for the display", t_teach_result, 0);
    fresh(); boot("stopping in pre-brew stops the pump", t_prebrew_stop, 0);
    fresh(); boot("EEPROM without second copy: every single wrong bit", t_every_bit, 0);
    fresh(); boot("EEPROM without second copy: 20,000 random contents", t_random_eeprom, 0);
    fresh(); boot("second copy: every single wrong bit in the whole EEPROM", t_copy_every_bit, 0);
    fresh(); boot("second copy: 20,000 times heavy damage to one of the two", t_copy_heavy_damage, 0);
    fresh(); boot("second copy: power cut at every byte", t_copy_power_cut, 0);
    fresh(); ee[1] = 4; ee[0x36] = 1100 & 255; ee[0x37] = 1100 >> 8; ee[0x5D] = 99; ee[0x5E] = 0;
             boot("second copy: settings changed in 1.16 are kept", t_copy_after_116, 0);
    fresh(); boot("second copy: follows every change in normal use", t_copy_kept_in_use, 0);
    fresh(); boot("keys: every FN combination, order and timing", t_combinations, 0);
    fresh(); boot("keys: FN after 400 ms is a separate press", t_fn_late, 0);
    fresh(); boot("keys: a single key starts its own drink", t_single_keys, 0);
    fresh(); boot("keys: two drink keys start only the first", t_two_drinks, 0);
    fresh(); boot("keys: FN + power during a drink only stops it", t_off_in_drink, 0);
    fresh(); boot("keys: stopping acts on the press", t_stop_at_once, 0);
    fresh(); boot("keys: switching off twice stays off", t_off_twice, 0);
    fresh(); boot("keys: hold times of the menus", t_hold_times, 0);
    fresh(); boot("keys: one stuck key", t_stuck_keys, 0);
    fresh(); boot("keys: short bad contact", t_bad_contact, 0);
    fresh(); boot("lights on within 1 C of the coffee temperature", t_ready_light, 0);
    fresh(); boot("warm-up timer: 5 minutes, READY, then a key", t_warmup, 0);
    fresh(); boot("warm-up timer: every key removes it, none when warm", t_warmup_keys, 0);
    fresh(); boot("scale: a key without weight is the normal volume shot", t_volume_key, 0);
    fresh(); boot("scale: teaching stores the weight, or clears it", t_teach_scale, 0);
    fresh(); boot("scale: stops at the taught weight", t_weight_shot, 0);
    fresh(); boot("scale: NO SCALE question, same key, other key, 10 s, scale off", t_no_scale, 0);
    fresh(); boot("scale: lost halfway goes on to the volume", t_scale_lost, 0);
    fresh(); boot("scale: a cup put down or lifted is not coffee", t_bumps, 0);
    fresh(); boot("scale: volume backup 120 %, Stopped: volume", t_backup, 0);
    fresh(); boot("scale: keys, module and off stop a weight shot", t_weight_stops, 0);
    fresh(); boot("FN + 4: scale on and off ...", t_fn4, 0);
             boot("  ... still off after a power cut", t_fn4_kept, 0);
    fresh(); boot("module text: a key only removes it; limits; menus hide it", t_text, 0);
    fresh(); boot("teaching again replaces dose, limit and weight", t_reteach, 0);
    fresh(); ee[0x300] = 0x77; boot("weights damaged: all off, no alarm", t_weights_damaged, 0);
    fresh(); boot("temperatures match the PT1000 standard", t_formula, 0);
             boot("all texts fit the display", t_texts, 0);
    printf("%d of %d passed\n", total - bad, total);
    return bad != 0;
}
