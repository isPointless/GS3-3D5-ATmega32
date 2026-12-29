/* settings.c - EEPROM storage with validity checks. */
#include <avr/eeprom.h>
#include <avr/pgmspace.h>
#include <avr/wdt.h>
#include <string.h>
#include "config.h"
#include "core/settings.h"
#include "vitals/alarms.h"

/* EEPROM addresses used by firmware 1.16 */
enum {
    EE_STATE    = 0x01,
    EE_SETTINGS = 0x02,
    EE_DOSES    = 0x5D,
    EE_SCHEDULE = 0x72,
    EE_COUNTERS = 0x77,
    EE_LITRES   = 0x8B,
    /* new, far away from the 1.16 data */
    EE_COPY     = 0x200,                /* address in the copy = this + original */
    EE_COPY_CHECK = 0x280,
    EE_WEIGHTS    = 0x300,
    EE_WEIGHTS_CHECK = EE_WEIGHTS + sizeof(weights_t),
    EE_PROBE_LOCK = 0x3F0
};

settings_t settings;
doses_t    doses;
schedule_t schedule;
counters_t counters;
weights_t  weights;

_Static_assert(sizeof(settings_t) == 91, "must match the 1.16 EEPROM layout");
_Static_assert(sizeof(doses_t)    == 11, "must match the 1.16 EEPROM layout");
_Static_assert(sizeof(counters_t) == 20, "must match the 1.16 EEPROM layout");
_Static_assert(offsetof(settings_t, setpoint) == 50, "must match the 1.16 EEPROM layout");
_Static_assert(offsetof(settings_t, shots_since_service) == 87, "must match the 1.16 EEPROM layout");

static const limits_t limits_c PROGMEM = { 1100,  800, 1330, 200, 200, 20, 200 };
static const limits_t limits_f PROGMEM = { 2300, 1760, 2714, 680, 360, 36, 360 };
static const uint16_t default_dose[DOSE_KEYS] PROGMEM = { 110, 220, 150, 300, DOSE_CONTINUOUS };
static const char default_name[17]  PROGMEM = "LA MARZOCCO GS/3";
static const char default_phone[17] PROGMEM = "                ";

const limits_t *settings_limits(void)
{
    static limits_t limits;
    memcpy_P(&limits, settings.fahrenheit ? &limits_f : &limits_c, sizeof limits);
    return &limits;
}

uint16_t to_display_unit(uint16_t celsius_x10)
{
    if (!settings.fahrenheit) return celsius_x10;
    return (celsius_x10 * 18U + 3200U + 4U) / 10U;
}

/* ---- Saving ----------------------------------------------------------- */

static uint8_t *eeprom_address(const void *field)
{
    const uint8_t *p = field;
    #define IN(block, base) \
        if (p >= (uint8_t *)&block && p < (uint8_t *)&block + sizeof block) \
            return (uint8_t *)(uint16_t)(base + (p - (uint8_t *)&block))
    IN(settings, EE_SETTINGS);
    IN(doses,    EE_DOSES);
    IN(schedule, EE_SCHEDULE);
    IN(counters, EE_COUNTERS);
    IN(weights,  EE_WEIGHTS);
    #undef IN
    return 0;
}

/* ---- Second copy ------------------------------------------------------
 * Always written after the original, with the check number last. So:
 *   check number right -> the copy is good, and repairs the original
 *   check number wrong -> power was cut while writing the copy, or the copy is
 *                         damaged: the original counts, the copy is made again
 * The state byte gets a mark. 1.16 overwrites it without the mark when it is
 * switched on. Settings changed there are then kept, not "repaired".        */
#define STATE_MARK 0xA0
static bool copy_in_use;                 /* after loading or a factory reset */

/* Everything except the counters; those change with every drink. */
static bool is_copied(uint8_t address)
{
    const uint8_t shots = EE_SETTINGS + offsetof(settings_t, shots_since_service);
    return address >= EE_SETTINGS && address < EE_COUNTERS && !(address >= shots && address < EE_DOSES);
}

static uint8_t *at(uint16_t address) { return (uint8_t *)address; }

static uint16_t copy_check_number(void)  /* CRC-16 */
{
    uint16_t crc = 0xFFFF;
    for (uint8_t i = EE_SETTINGS; i < EE_COUNTERS; i++) {
        if (!is_copied(i)) continue;
        crc ^= (uint16_t)eeprom_read_byte(at(EE_COPY + i)) << 8;
        for (uint8_t bit = 0; bit < 8; bit++) crc = crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1;
    }
    return crc;
}

static bool copy_is_good(void)
{
    return eeprom_read_word((uint16_t *)EE_COPY_CHECK) == copy_check_number();
}

/* Only bytes that differ are written (8.5 ms each, 0.9 s for all of them). */
static void copy_bytes(uint16_t to, uint16_t from, uint8_t first, uint8_t size)
{
    wdt_reset();
    for (uint8_t i = first; i < first + size; i++)
        if (is_copied(i)) eeprom_update_byte(at(to + i), eeprom_read_byte(at(from + i)));
}

static void copy_make(uint8_t first, uint8_t size)
{
    copy_bytes(EE_COPY, 0, first, size);
    eeprom_update_word((uint16_t *)EE_COPY_CHECK, copy_check_number());
}

static void copy_make_all(void)
{
    if (!KEEP_SETTINGS_COPY) return;
    copy_make(EE_SETTINGS, EE_COUNTERS - EE_SETTINGS);
    copy_in_use = true;
}

static void repair_from_copy(void)
{
    if (!KEEP_SETTINGS_COPY) return;
    copy_in_use = false;
    bool same_firmware = (eeprom_read_byte((uint8_t *)EE_STATE) & 0xF0) == STATE_MARK;
    if (same_firmware && copy_is_good())
        copy_bytes(0, EE_COPY, EE_SETTINGS, EE_COUNTERS - EE_SETTINGS);
}

/* The weights have no second copy: when damaged they are switched off, so
 * every key simply stops at its volume.                                    */
static uint8_t weights_check(void)
{
    uint8_t sum = 0x5A;
    for (uint8_t i = 0; i < sizeof weights; i++) sum += ((uint8_t *)&weights)[i];
    return sum;
}

static void weights_default(void)
{
    memset(&weights, 0, sizeof weights);
    weights.scale_on       = 1;
    weights.backup_percent = WEIGHT_BACKUP_PERCENT;
    memcpy(weights.taught, doses.dose, sizeof weights.taught);
}

void settings_save_field(const void *field, uint8_t size)
{
    uint8_t *address = eeprom_address(field);
    if (!address) return;
    if ((uint16_t)(uintptr_t)address >= EE_WEIGHTS) {
        eeprom_update_block(field, address, size);
        eeprom_update_byte((uint8_t *)EE_WEIGHTS_CHECK, weights_check());
        return;
    }
    uint8_t first = (uint8_t)(uintptr_t)address;
    bool copy = KEEP_SETTINGS_COPY && copy_in_use && is_copied(first);
    bool good = copy && copy_is_good();
    eeprom_update_block(field, address, size);
    if (!copy)     return;
    else if (good) copy_make(first, size);
    else           copy_make_all();
}

uint8_t stored_state_read(void)
{
    uint8_t state = eeprom_read_byte((uint8_t *)EE_STATE);
    return KEEP_SETTINGS_COPY && (state & 0xF0) == STATE_MARK ? state & 0x0F : state;
}

void stored_state_write(uint8_t state)
{
    if (KEEP_SETTINGS_COPY) state |= STATE_MARK;
    eeprom_update_byte((uint8_t *)EE_STATE, state);
}

uint16_t stored_litres_read(void)           { return eeprom_read_word((uint16_t *)EE_LITRES); }
void     stored_litres_write(uint16_t l)    { eeprom_update_word((uint16_t *)EE_LITRES, l); }

/* One wrong bit is tolerated either way: the lock is not lost, and a damaged
 * or never written cell does not block a healthy machine.                  */
#define PROBE_LOCKED 0xA5
bool stored_probe_lock_read(void)
{
    uint8_t wrong = eeprom_read_byte((uint8_t *)EE_PROBE_LOCK) ^ PROBE_LOCKED;
    return (wrong & (wrong - 1)) == 0;              /* no or one bit differs */
}
void stored_probe_lock_write(bool locked) { eeprom_update_byte((uint8_t *)EE_PROBE_LOCK, locked ? PROBE_LOCKED : 0); }

void settings_change_unit(bool fahrenheit)
{
    if (fahrenheit == settings.fahrenheit) return;
    settings.fahrenheit = fahrenheit;
    uint16_t *difference[3] = { &settings.pid_band, &settings.coffee_display_offset, &settings.offset_reserved };
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
        uint16_t *t = &settings.setpoint[b];
        *t = fahrenheit ? to_display_unit(*t) : ((*t - 320U) * 10U + 9U) / 18U;
    }
    for (uint8_t i = 0; i < 3; i++) {
        uint16_t *d = difference[i];
        *d = fahrenheit ? (*d * 18U + 5U) / 10U : (*d * 10U + 9U) / 18U;
    }
    settings_save_field(&settings, sizeof settings);
}

/* ---- Checking --------------------------------------------------------- */

static bool repaired;

static void check_u8(uint8_t *value, uint8_t min, uint8_t max, uint8_t fallback)
{
    if (*value < min || *value > max) { *value = fallback; repaired = true; }
}

static void check_u16(uint16_t *value, uint16_t max, uint16_t fallback)
{
    if (*value > max) { *value = fallback; repaired = true; }
}

static void check_min(uint16_t *value, uint16_t min, uint16_t fallback)
{
    if (CHECK_ALL_SETTINGS && *value < min) { *value = fallback; repaired = true; }
}

static void check_text(char *text, uint8_t max_char, const char *fallback)
{
    for (uint8_t i = 0; i < 16; i++) {
        if ((uint8_t)text[i] < ' ' || (uint8_t)text[i] > max_char) {
            memcpy_P(text, fallback, 17);
            repaired = true;
            return;
        }
    }
}

static void check_settings(void)
{
    repaired = false;
    check_u8(&settings.probe_sensitivity, 0, 2, PROBE_MID);
    check_u8(&settings.fill_stop_delay_s,  2, 9, 2);
    check_u8(&settings.fill_start_delay_s, 2, 9, 2);
    check_u8(&settings.language, 0, 2, 0);
    check_text(settings.name,  0x5A, default_name);
    check_text(settings.phone, 0x39, default_phone);
    check_u8(&settings.one_heater_at_a_time, 0, 1, 1);
    check_u8(&settings.tank_present, 0, 1, 1);
    check_u8(&settings.tea_with_pump, 0, 1, 0);
    check_u8(&settings.prebrew, 0, 1, 0);

    static const uint8_t off_default[4] PROGMEM = { 18, 24, 0, 0 };
    static const uint8_t on_default[4]  PROGMEM = {  6,  8, 0, 0 };
    for (uint8_t i = 0; i < 4; i++)
        if (settings.prebrew_off[i] > 50) { memcpy_P(settings.prebrew_off, off_default, 4); repaired = true; break; }
    for (uint8_t i = 0; i < 4; i++)
        if (settings.prebrew_on[i]  > 50) { memcpy_P(settings.prebrew_on,  on_default,  4); repaired = true; break; }

    check_u8(&settings.service_shots_x100, 0, 250, 0);
    check_u8(&settings.fahrenheit, 0, 1, 0);

    const limits_t *limit = settings_limits();
    check_u16(&settings.setpoint[COFFEE], limit->coffee_max, settings.fahrenheit ? 1976 : 920);
#if CHECK_STEAM_SETPOINT
    check_u16(&settings.setpoint[STEAM],  limit->steam_max,  settings.fahrenheit ? 2480 : 1200);
#endif
    check_u16(&settings.pid_band, limit->band_max, settings.fahrenheit ? 90 : 50);
    check_min(&settings.setpoint[COFFEE], limit->coffee_min, settings.fahrenheit ? 1976 : 920);
    check_min(&settings.setpoint[STEAM],  limit->steam_min,  settings.fahrenheit ? 2480 : 1200);
    check_min(&settings.pid_band,         limit->band_min,   settings.fahrenheit ? 90 : 50);
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
        check_u16(&settings.kp[b], 999, 80);
        check_u16(&settings.ki[b], 999, 15);
        check_u16(&settings.kd[b], 999, 100);
    }
    bool important = repaired;
#if CHECK_ALL_SETTINGS
    /* Display and reminders only: repaired without an alarm. */
    check_u16(&settings.coffee_display_offset, limit->offset_max, limit->offset_max / 2);
    check_u16(&settings.filter_litres, 9999, 0);
    check_u8(&settings.clock_format, 0, 1, 0);
    check_u8(&settings.show_shot_timer, 0, 1, 0);
    if (settings.shots_since_service > 999999UL) { settings.shots_since_service = 0; repaired = true; }
#endif
    if (repaired)  settings_save_field(&settings, sizeof settings);
    if (important) alarm_set(ALARM_CORRUPT_DATA);
}

static void check_doses(void)
{
    repaired = false;
    for (uint8_t i = 0; i < DOSE_KEYS; i++)
        check_u16(&doses.dose[i], DOSE_CONTINUOUS, pgm_read_word(&default_dose[i]));
    check_u8(&doses.tea_seconds, 0, 200, 16);
    if (repaired) {
        settings_save_field(&doses, sizeof doses);
        alarm_set(ALARM_CORRUPT_DATA);
    }
}

static void check_time(uint8_t *value, uint8_t max)
{
    if (*value != TIME_DISABLED && *value > max) { *value = TIME_DISABLED; repaired = true; }
}

static void check_schedule(void)
{
    repaired = false;
    check_time(&schedule.on_hour, 23);
    check_time(&schedule.on_minute, 59);
    check_time(&schedule.off_hour, 23);
    check_time(&schedule.off_minute, 59);
    check_u8(&schedule.closed_day, 0, 7, 0);
    if (repaired) {
        settings_save_field(&schedule, sizeof schedule);
        alarm_set(ALARM_CORRUPT_DATA);
    }
}

void settings_load(void)
{
    repair_from_copy();
    eeprom_read_block(&settings, (void *)EE_SETTINGS, sizeof settings);
    check_settings();
    eeprom_read_block(&doses, (void *)EE_DOSES, sizeof doses);
    check_doses();
    eeprom_read_block(&schedule, (void *)EE_SCHEDULE, sizeof schedule);
    check_schedule();
    eeprom_read_block(&counters, (void *)EE_COUNTERS, sizeof counters);
    if (counters.total_b >= 1000000UL) {
        counters.total_b = 0;
        settings_save_field(&counters.total_b, sizeof counters.total_b);
    }
    copy_make_all();

    /* Without the link there is no scale: the weights stay out of the EEPROM. */
    if (!LINK_PROTOCOL) { weights_default(); return; }
    eeprom_read_block(&weights, (void *)EE_WEIGHTS, sizeof weights);
    bool good = eeprom_read_byte((uint8_t *)EE_WEIGHTS_CHECK) == weights_check()
             && weights.scale_on <= 1 && weights.backup_percent >= 100 && weights.backup_percent <= 200;
    for (uint8_t i = 0; i < 4; i++)
        if (weights.weight[i] && (weights.weight[i] < WEIGHT_TEACH_MIN || weights.weight[i] > 1500)) good = false;
    for (uint8_t i = 0; i < DOSE_KEYS; i++)
        if (weights.taught[i] < 1 || weights.taught[i] > DOSE_CONTINUOUS) good = false;
    if (!good) {
        weights_default();
        settings_save_field(&weights, sizeof weights);
    }
}

/* For the probe test, which runs without the other settings. */
void settings_load_sensitivity(void)
{
    uint8_t stored = eeprom_read_byte((uint8_t *)EE_SETTINGS + offsetof(settings_t, probe_sensitivity));
    settings.probe_sensitivity = stored <= PROBE_HIGH ? stored : PROBE_MID;
}

void settings_factory_reset(void)
{
    copy_in_use = false;                /* made again at the end */
    memset(&settings, 0, sizeof settings);
    settings.probe_sensitivity  = PROBE_MID;
    settings.fill_stop_delay_s  = 2;
    settings.fill_start_delay_s = 2;
    memcpy_P(settings.name,  default_name,  17);
    memcpy_P(settings.phone, default_phone, 17);
    settings.tank_present         = 1;
    settings.one_heater_at_a_time = 1;
    settings.prebrew_off[0] = 18;  settings.prebrew_on[0] = 6;
    settings.prebrew_off[1] = 24;  settings.prebrew_on[1] = 8;
    settings.setpoint[COFFEE] = 920;
    settings.setpoint[STEAM]  = 1200;
    settings.pid_band         = 50;
    settings.coffee_display_offset = 100;
    settings.offset_reserved       = 100;
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
        settings.kp[b] = 80;
        settings.ki[b] = 15;
        settings.kd[b] = 100;
    }
    settings_save_field(&settings, sizeof settings);

    memcpy_P(doses.dose, default_dose, sizeof doses.dose);
    doses.tea_seconds = 12;
    settings_save_field(&doses, sizeof doses);

    memset(&schedule, TIME_DISABLED, 4);
    schedule.closed_day = 0;
    settings_save_field(&schedule, sizeof schedule);

    memset(&counters, 0, sizeof counters);
    settings_save_field(&counters, sizeof counters);
    copy_make_all();

    weights_default();
    if (LINK_PROTOCOL) settings_save_field(&weights, sizeof weights);
}
