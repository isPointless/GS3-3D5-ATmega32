/* screen.c - see screen.h. The settings screens and the technician menu look
 * as in 1.16; the other screens have a new layout.                          */
#include <avr/pgmspace.h>
#include <string.h>
#include "display/screen.h"
#include "vitals/alarms.h"
#include "core/brew.h"
#include "core/drain.h"
#include "display/lcd.h"
#include "display/texts.h"
#include "app/machine.h"
#include "app/menu.h"
#include "io/outputs.h"
#include "io/rtc.h"
#include "io/sensors.h"
#include "io/timing.h"
#include "core/settings.h"
#include "core/tea.h"
#include "core/warmup.h"
#include "vitals/heating.h"
#include "app/notice.h"
#include "core/scale.h"

static void text(uint8_t line, uint8_t column, PGM_P s)
{
    char c;
    while (column < LCD_COLUMNS && (c = pgm_read_byte(s++))) lcd_text[line][column++] = c;
}

static void show(uint8_t line, uint8_t column, text_id_t id)
{
    text(line, column, text_get(settings.language, id));
}

static void number(uint8_t line, uint8_t last_column, uint16_t v, uint8_t digits, char pad)
{
    for (uint8_t i = 0; i < digits; i++) {
        lcd_text[line][last_column - i] = (v || i == 0) ? (char)('0' + v % 10) : pad;
        v /= 10;
    }
}

static void tenths(uint8_t line, uint8_t last_column, uint16_t v)      /* "120.0" */
{
    number(line, last_column, v % 10, 1, '0');
    lcd_text[line][last_column - 1] = '.';
    number(line, last_column - 2, v / 10, 3, ' ');
}

static char unit(void)
{
    return settings.fahrenheit ? 'F' : 'C';
}

static void degrees(uint8_t line, uint8_t last_column, uint16_t v)    /* "120.0°C" */
{
    tenths(line, last_column - 2, v);
    lcd_text[line][last_column - 1] = LCD_DEGREE;
    lcd_text[line][last_column] = unit();
}

/* Settings blink as in 1.16: the value is gone 0.6 s of every 1.1 s. */
static bool dark(void)
{
    return blink_slow < 6;
}

/* A temperature setting as 1.16 shows it, "     92.0 °C": the number ends in
 * last_digit, the unit stays while the number blinks.                     */
static void setting_degrees(uint8_t last_digit, uint16_t v, bool negative)
{
    lcd_text[1][last_digit + 2] = LCD_DEGREE;
    lcd_text[1][last_digit + 3] = unit();
    if (dark()) return;
    tenths(1, last_digit, v);
    if (negative) lcd_text[1][last_digit - 3 - (v >= 100) - (v >= 1000)] = '-';
}

/* 24 h: "15:07", 12 h: " 3:07p". Six places. */
static void time_of_day(uint8_t line, uint8_t column, uint8_t hour, uint8_t minute)
{
    if (settings.clock_format == 1) {
        lcd_text[line][column + 5] = hour < 12 ? 'a' : 'p';
        hour = hour % 12 ? hour % 12 : 12;
        number(line, column + 1, hour, 2, ' ');
    } else {
        number(line, column + 1, hour, 2, '0');
    }
    lcd_text[line][column + 2] = ':';
    number(line, column + 4, minute, 2, '0');
}

static void clear(uint8_t line, uint8_t column, uint8_t count)
{
    memset(&lcd_text[line][column], ' ', count);
}

static uint16_t coffee_shown(void)
{
    uint16_t zero  = settings.fahrenheit ? 180 : 100;
    uint16_t shown = temperature(COFFEE) + settings.coffee_display_offset;
    return shown > zero ? shown - zero : 0;
}

/* Alarm texts, most urgent first. */
static const struct { uint16_t mask; uint8_t id; } alarm_text[] PROGMEM = {
    { ALARM_FILL_TIMEOUT,  T_FILL_TIMEOUT },
    { ALARM_TANK_EMPTY,    T_TANK_EMPTY },
    { ALARM_LEVEL_PROBE,   T_LEVEL_PROBE },
    { ALARM_STEAM_PROBE,   T_STEAM_PROBE },
    { ALARM_COFFEE_PROBE,  T_COFFEE_PROBE },
    { ALARM_FLOWMETER,     T_NO_FLOW },
    { ALARM_CORRUPT_DATA,  T_SETTINGS_RESET },
    { ALARM_CLOCK_INVALID, T_SET_CLOCK },
    { ALARM_FILTER,        T_CHANGE_FILTER },
    { ALARM_SERVICE,       T_SERVICE_DUE },
};

static bool phone_stored(void)
{
    for (uint8_t i = 0; i < LCD_COLUMNS; i++) if (settings.phone[i] != ' ') return true;
    return false;
}

/* "Service due" takes turns with the service phone number, as in the manual. */
static bool show_alarm(uint8_t line, bool phone_turn)
{
    for (uint8_t i = 0; i < sizeof alarm_text / sizeof alarm_text[0]; i++)
        if (alarm_active(pgm_read_word(&alarm_text[i].mask))) {
            uint8_t id = pgm_read_byte(&alarm_text[i].id);
            if (id == T_SERVICE_DUE && phone_turn && phone_stored()) memcpy(lcd_text[line], settings.phone, LCD_COLUMNS);
            else                                                     show(line, 0, id);
            return true;
        }
    return false;
}

/* The character being changed blinks: in the name as in 1.16 (it goes
 * blank), in the phone number as a "_".                                   */
static void show_characters(const char *stored, bool name)
{
    char c = menu_edit_value() == PHONE_SPACE ? ' ' : (char)menu_edit_value();
    memcpy(lcd_text[1], stored, LCD_COLUMNS);
    if (name) lcd_text[1][menu_name_position()] = dark() ? ' ' : c;
    else      lcd_text[1][menu_name_position()] = blink_slow < 3 ? '_' : c;
}

/* "15:07  Wed   24h", the part being changed blinks. */
static void show_clock_editor(uint8_t item, uint8_t v)
{
    bool dark = blink_slow < 3;
    show(0, 0, T_CLOCK);
    time_of_day(1, 0, item == EDIT_CLOCK_HOUR   ? v : clock_now.hour,
                      item == EDIT_CLOCK_MINUTE ? v : clock_now.minute);
    show(1, 7, T_MONDAY - 1 + (item == EDIT_CLOCK_DAY ? v : clock_now.weekday));
    uint8_t format = item == EDIT_CLOCK_FORMAT ? v : settings.clock_format;
    text(1, 12, format == 1 ? PSTR("12h") : PSTR("24h"));
    if (!dark) return;
    if (item == EDIT_CLOCK_HOUR)   clear(1, 0, 2);
    if (item == EDIT_CLOCK_MINUTE) clear(1, 3, 2);
    if (item == EDIT_CLOCK_DAY)    clear(1, 7, 4);
    if (item == EDIT_CLOCK_FORMAT) clear(1, 12, 3);
}

static void show_schedule_editor(uint8_t item, uint8_t v)
{
    bool    on     = item < EDIT_OFF_HOUR;
    bool    hour   = item == EDIT_ON_HOUR || item == EDIT_OFF_HOUR;
    uint8_t minute = on ? schedule.on_minute : schedule.off_minute;
    show(0, 0, on ? T_AUTO_ON : T_AUTO_OFF);
    if (hour && v == HOUR_NOT_USED) { text(1, 0, PSTR("--:--")); return; }
    if (hour) time_of_day(1, 0, v, minute > 59 ? 0 : minute);
    else      time_of_day(1, 0, on ? schedule.on_hour : schedule.off_hour, v);
    if (blink_slow < 3) clear(1, hour ? 0 : 3, 2);
}

static void show_counter(uint8_t i)
{
    uint32_t n;
    if (i == 0)      { show(0, 0, T_COUNT_TOTAL);      n = counters.total_b; }
    else if (i <= 4) { show(0, 0, T_COUNT_KEY);        n = counters.per_key[i - 1]; lcd_text[0][14] = '0' + i; }
    else if (i == 5) { show(0, 0, T_COUNT_CONTINUOUS); n = counters.per_key[4]; }
    else if (i == 6) { show(0, 0, T_COUNT_TEA);        n = counters.tea; }
    else             { show(0, 0, T_COUNT_SERVICE);    n = settings.shots_since_service; }
    for (uint8_t column = 9; ; column--) {
        lcd_text[1][column] = '0' + n % 10;
        n /= 10;
        if (n == 0 || column == 0) break;
    }
}

static void show_gains(uint8_t index)                   /* "  8.0 0.15 10.0", as 1.16 */
{
    uint8_t  boiler = index / 3, field = index % 3;
    uint16_t v[3] = { settings.kp[boiler], settings.ki[boiler], settings.kd[boiler] };
    v[field] = menu_edit_value();
    show(0, 0, boiler == COFFEE ? T_GAINS_COFFEE : T_GAINS_STEAM);
    bool off = dark();
    if (!(off && field == 0)) { number(1, 2, v[0] / 10, 2, ' '); lcd_text[1][3] = '.'; number(1, 4, v[0] % 10, 1, '0'); }
    if (!(off && field == 1)) { number(1, 6, v[1] / 100, 1, '0'); lcd_text[1][7] = '.'; number(1, 9, v[1] % 100, 2, '0'); }
    if (!(off && field == 2)) { number(1, 12, v[2] / 10, 2, ' '); lcd_text[1][13] = '.'; number(1, 14, v[2] % 10, 1, '0'); }
}

static void show_offset(uint16_t v)                     /* "     -0.3 °C" */
{
    uint16_t zero = settings.fahrenheit ? 180 : 100;
    show(0, 0, T_OFFSET);
    setting_degrees(8, v < zero ? zero - v : v - zero, v < zero);
}

/* A choice such as HALF or FULL: blinks as a whole. */
static void show_choice(text_id_t title, text_id_t value)
{
    show(0, 0, title);
    if (!dark()) show(1, 0, value);
}

static void show_editor(void)
{
    uint8_t  item = menu_edit_item();
    uint16_t v    = menu_edit_value();

    if (item >= EDIT_PREBREW_TIMES && item < EDIT_LANGUAGE) {   /* "Espresso    0.6" */
        uint8_t i = item - EDIT_PREBREW_TIMES;
        show(0, 0, i < 4 ? T_PREBREW_ON : T_PREBREW_OFF);
        show(1, 0, T_DOSE_1 + (i & 3));
        if (!dark()) { number(1, 12, v / 10, 1, '0'); lcd_text[1][13] = '.'; number(1, 14, v % 10, 1, '0'); }
        return;
    }
    if (item >= EDIT_GAINS && item < EDIT_PID_BAND) { show_gains(item - EDIT_GAINS); return; }
    if (item >= EDIT_CLOCK_HOUR && item <= EDIT_CLOCK_FORMAT) { show_clock_editor(item, v); return; }
    if (item >= EDIT_ON_HOUR && item <= EDIT_OFF_MINUTE)      { show_schedule_editor(item, v); return; }
    if (item >= EDIT_COUNTERS)                                { show_counter(item - EDIT_COUNTERS); return; }

    switch (item) {
    /* as in 1.16 */
    case EDIT_COFFEE_TEMP:    show(0, 0, T_SET_COFFEE);    setting_degrees(8, v, false); break;
    case EDIT_STEAM_TEMP:     show(0, 0, T_SET_STEAM);     setting_degrees(8, v, false); break;
    case EDIT_PREBREW:        show_choice(T_PREBREW,       v ? T_ENABLED : T_DISABLED); break;
    case EDIT_LANGUAGE:       show_choice(T_LANGUAGE,      T_LANG_ITALIAN + v); break;
    case EDIT_NAME:           show(0, 0, T_NAME);          show_characters(settings.name, true); break;
    case EDIT_HEATING:        show_choice(T_HEATING,       v ? T_HALF : T_FULL); break;
    case EDIT_TANK:           show_choice(T_TANK,          v ? T_PRESENT : T_ABSENT); break;
    case EDIT_TEA_PUMP:       show_choice(T_TEA_WATER,     v ? T_WITH_PUMP : T_WITHOUT_PUMP); break;
    case EDIT_SENSITIVITY:    show_choice(T_SENSITIVITY,   T_LOW + v); break;
    case EDIT_SERVICE_CYCLES:                                                   /* "000", "2500" */
        show(0, 0, T_SERVICE_CYCLES);
        if (!dark()) { number(1, 7, v, 3, ' '); lcd_text[1][8] = lcd_text[1][9] = '0'; }
        break;
    case EDIT_UNIT:
        show(0, 0, T_UNIT);
        if (!dark()) { lcd_text[1][6] = LCD_DEGREE; lcd_text[1][7] = v ? 'F' : 'C'; }
        break;
    case EDIT_PID_BAND:       show(0, 0, T_PID_BAND);      setting_degrees(7, v, false); break;
    case EDIT_OFFSET:         show_offset(v); break;
    case EDIT_FILTER_LITRES:  show(0, 0, T_FILTER_LITRES); if (!dark()) number(1, 8, v, 4, ' '); break;
    /* user menu */
    case EDIT_START:          show(0, 0, T_USER_MENU);     show(1, 0, T_OPEN_LEAVE); break;
    case EDIT_CLOSED_DAY:     show(0, 0, T_CLOSED_DAY);    show(1, 0, T_NO_DAY + v); break;
    case EDIT_PHONE:          show(0, 0, T_PHONE);         show_characters(settings.phone, false); break;
    case EDIT_SHOT_TIMER:     show(0, 0, T_SHOT_TIMER);    show(1, 0, v ? T_ON : T_OFF); break;
    }
}

static bool show_drain(void)
{
    static const uint8_t lines[][2] PROGMEM = {
        [DRAIN_RELEASE]   = { T_DRAIN,        T_RELEASE_KEYS },
        [DRAIN_COUNTDOWN] = { T_HOT_WATER_IN, T_KEY_CANCELS },
        [DRAIN_OPEN]      = { T_DRAINING,     T_KEY_STOPS },
        [DRAIN_TOO_COLD]  = { T_TOO_COLD,     T_TO_DRAIN },
        [DRAIN_ENDED]     = { T_DRAINED,      T_KEY_REFILLS },
        [DRAIN_PROBE_BAD] = { T_LEVEL_PROBE,  T_HEAT_BLOCKED },
    };
    drain_phase_t phase = drain_phase();
    if (phase == DRAIN_IDLE) return false;
    show(0, 0, pgm_read_byte(&lines[phase][0]));
    show(1, 0, pgm_read_byte(&lines[phase][1]));
    if (phase == DRAIN_COUNTDOWN || phase == DRAIN_OPEN) number(0, 14, drain_seconds_left(), 3, ' ');
    return true;
}

/* Probe test. Only the probe sensitivity is loaded here, so the text is the
 * same in every language and the temperatures are always in C.
 *     "Coffee 581  92.0"      reading, temperature
 *     "Steam  873 open "
 * and after a key:
 *     "Boiler 0.35V wet"      voltage at the chip, what the firmware makes of it
 *     "Tank   3.70V dry"                                                    */
static void show_temperature_probe(uint8_t line, uint8_t boiler)
{
    uint16_t reading = temperature_raw(boiler);
    text(line, 0, boiler == COFFEE ? PSTR("Coffee") : PSTR("Steam"));
    number(line, 9, reading, 3, ' ');
    if (reading < PROBE_READING_MIN)      text(line, 11, PSTR("short"));
    else if (reading > PROBE_READING_MAX) text(line, 11, PSTR("open"));
    else                                  tenths(line, 15, temperature(boiler));
}

static void show_level_probe(uint8_t line, uint16_t reading, bool wet)
{
    uint16_t volts = (reading * 125UL + 128) / 256;        /* x 100 */
    text(line, 0, line ? PSTR("Tank    .  V") : PSTR("Boiler  .  V"));
    number(line, 7, volts / 100, 1, '0');
    number(line, 10, volts % 100, 2, '0');
    text(line, 13, wet ? PSTR("wet") : PSTR("dry"));
}

static void show_probe_test(void)
{
    if (machine_probe_test_levels()) {
        show_level_probe(0, boiler_level_raw(), boiler_probe_wet());
        show_level_probe(1, tank_level_raw(),   tank_probe_wet());
    } else {
        show_temperature_probe(0, COFFEE);
        show_temperature_probe(1, STEAM);
    }
}

/* "18.4g", ending in last_column. */
static void grams(uint8_t line, uint8_t last_column, int16_t v)
{
    tenths(line, last_column - 1, v > 0 ? v : 0);
    lcd_text[line][last_column] = 'g';
}

/* "Shot  23 s 18.4g": with a live scale also the weight in the cup. */
static void show_shot(void)
{
    bool weigh = scale_live();
    uint8_t s = brew_seconds();
    show(1, 0, settings.show_shot_timer && !weigh ? T_SHOT : T_SHOT_PLAIN);
    if (settings.show_shot_timer) {
        if (!weigh) { number(1, 9, s, 3, ' '); return; }
        number(1, 7, s, s >= 100 ? 3 : 2, ' ');
        lcd_text[1][9] = 's';
    }
    if (weigh) grams(1, 15, scale_in_cup());
}

/* After teaching a drink: "OK  123 ticks", the flowmeter pulses that were stored,
 * with a scale "OK  123t   36.2g". Hot water runs on time: "OK   12 s".     */
static bool show_teach_result(void)
{
    if (!menu_is_teaching() || !drinks_idle()) return false;
    uint8_t key = brew_active_key();
    switch (teach_result) {
    case TEACH_DOSE:
        if (key && key <= 4 && weights.weight[key - 1]) {
            text(1, 0, PSTR("OK"));
            number(1, 6, doses.dose[key - 1], 4, ' ');
            lcd_text[1][7] = 't';
            grams(1, 15, weights.weight[key - 1]);
            return true;
        }
        show(1, 0, T_TAUGHT);
        number(1, 6, doses.dose[key - 1], 4, ' ');
        return true;
    case TEACH_TIME:
        text(1, 0, PSTR("OK      s"));
        number(1, 6, doses.tea_seconds, 4, ' ');
        return true;
    case TEACH_NO_FLOW:    show(1, 0, T_TAUGHT_NO_FLOW); return true;
    case TEACH_NOT_STORED: show(1, 0, T_NOT_STORED);     return true;
    default:               return false;
    }
}

/* " █  92.3°C": the box shows the heater output as the PID switches it,
 * empty when the heater is off for now, gone when heating is blocked.      */
static void show_boiler(uint8_t line, uint8_t boiler, uint16_t shown)
{
    bool on = boiler == COFFEE ? coffee_heater_is_on() : relay_is_on(RELAY_STEAM_HEATER);
    lcd_text[line][1] = heating_blocked() ? ' ' : on ? LCD_BLOCK : LCD_BOX;
    degrees(line, 9, shown);
}

/* "09:00" at the end of the line, the colon blinks as in 1.16.
 * "--:--" while the clock does not run, so a wrong time is never shown.   */
static void show_clock(uint8_t line, bool colon)
{
    uint8_t column = settings.clock_format == 1 ? 10 : 11;
    if (alarm_active(ALARM_CLOCK_INVALID)) { text(line, 11, PSTR("--:--")); return; }
    time_of_day(line, column, clock_now.hour, clock_now.minute);
    if (!colon) lcd_text[line][column + 2] = ' ';
}

void screen_update(void)
{
    static uint8_t alternate;
    alternate++;
    bool colon = alternate % 10 < 5;
    memset(lcd_text, ' ', sizeof lcd_text);

    if (machine_state() == STATE_STARTING)   { text(0, 0, PSTR("GS3 C-core")); text(1, 0, PSTR("starting...")); return; }
    if (machine_state() == STATE_PROBE_TEST) { show_probe_test(); return; }
    if (machine_state() == STATE_RESET_DONE) { show(0, 0, T_RESET_DONE); show(1, 0, T_SWITCH_OFF_ON); return; }
    if (menu_is_editing()) { show_editor(); return; }
    if (show_drain()) return;
    if (question_key() && machine_is_on()) { show(0, 0, T_NO_SCALE); show(1, 0, T_CONTINUE); return; }

    if (menu_is_teaching()) {
        show(0, 0, T_TEACH);
    } else if (!machine_is_on()) {
        memcpy(lcd_text[0], settings.name, LCD_COLUMNS);
    } else if (brew_phase() >= BREW_CLEAN_ON) {
        show(0, 0, T_CLEANING);
    } else {
        show_boiler(0, COFFEE, coffee_shown());                       /* " █  92.3°C 09:00" */
        show_clock(0, colon);
    }

    /* A module text: on the whole display, or taking turns with the lower
     * line. Machine alarms still get their turn on the lower line.         */
    uint8_t module_text = text_visible();
    if (module_text == TEXT_WHOLE) memcpy(lcd_text[0], text_chars(), LCD_COLUMNS);

    bool turn = alternate & 0x10;                                       /* swaps every 1.6 s */
    if (turn && show_alarm(1, alternate & 0x20)) return;

    notice_t notice = notice_shown();
    if (notice) {
        show(1, 0, notice == NOTICE_STOPPED_VOLUME ? T_STOPPED_VOLUME
                 : notice == NOTICE_SCALE_ON ? T_SCALE_ON : T_SCALE_OFF);
        return;
    }
    if (module_text == TEXT_WHOLE || (module_text == TEXT_TURNS && turn)) {
        memcpy(lcd_text[1], text_chars() + (module_text == TEXT_WHOLE ? LCD_COLUMNS : 0), LCD_COLUMNS);
        return;
    }

    if (!machine_is_on()) {
        show(1, 0, T_STANDBY);                                      /* "OFF        09:00" */
        show_clock(1, colon);
    } else if (brew_running()) {
        show_shot();
    } else if (tea_running()) {
        show(1, 0, T_HOT_WATER);
    } else if (show_teach_result()) {
        /* done */
    } else if (warmup_shown()) {
        uint16_t left = warmup_seconds_left();
        show(1, 0, left ? T_READY_IN : T_READY);
        if (left) {
            number(1, 12, left / 60, 2, ' ');
            lcd_text[1][13] = ':';
            number(1, 15, left % 60, 2, '0');
        }
    } else {
        show_boiler(1, STEAM, temperature(STEAM));                    /* " □ 120.4°C" */
    }
}
