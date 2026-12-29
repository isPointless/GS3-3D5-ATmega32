/* link.c - see link.h. The protocol is described in docs/link-protocol.md;
 * the names below follow it.                                               */
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include "config.h"
#include "io/board.h"
#include "rs232/link.h"
#include "app/menu.h"
#include "io/timing.h"

#if !LINK_PROTOCOL
/* ---- 1.16 echo, REQUIRE_RS232_ECHO --------------------------------------- */

#define BAUD_1200     575               /* 11.0592 MHz / 16 / 1200 - 1 */
#define ECHO_TIMEOUT  200               /* ms */

static const uint8_t key_code[6] PROGMEM = { 0x11, 0x12, 0x13, 0x14, 0x19, 0x15 };

void link_init(void)
{
    UBRRH = BAUD_1200 >> 8;
    UBRRL = BAUD_1200 & 0xFF;
    UCSRC = _BV(URSEL) | _BV(UPM1) | _BV(UCSZ1) | _BV(UCSZ0);   /* 8E1 */
    UCSRB = _BV(RXEN) | _BV(TXEN);
}

static bool receive(uint8_t *byte)
{
    uint16_t start = millis();
    while (!(UCSRA & _BV(RXC))) {
        if ((uint16_t)(millis() - start) >= ECHO_TIMEOUT) return false;
    }
    bool ok = !(UCSRA & (_BV(FE) | _BV(DOR) | _BV(PE)));
    *byte = UDR;
    return ok;
}

bool link_confirm(uint8_t key)
{
    if (!REQUIRE_RS232_ECHO) return true;

    uint8_t code = pgm_read_byte(&key_code[key - 1]);
    uint8_t reply;

    while (UCSRA & _BV(RXC)) (void)UDR;                 /* drop old bytes */
    while (!(UCSRA & _BV(UDRE))) { }
    UDR = code;
    if (!receive(&reply)) return false;
    if (reply == code) return true;
    /* 1.16 also accepts these replies, presumably from a payment system */
    return menu_is_teaching() ? reply >= 0x0E : (reply >= 0x01 && reply <= 0x0F);
}

#else
/* ---- IoT module ----------------------------------------------------------- */
#include <avr/eeprom.h>
#include <string.h>
#include <util/crc16.h>
#include "app/machine.h"
#include "app/notice.h"
#include "core/brew.h"
#include "core/drain.h"
#include "core/scale.h"
#include "core/settings.h"
#include "core/statistics.h"
#include "core/tea.h"
#include "core/warmup.h"
#include "io/flow.h"
#include "io/keypad.h"
#include "io/outputs.h"
#include "io/rtc.h"
#include "io/sensors.h"
#include "io/temperature.h"
#include "vitals/alarms.h"
#include "vitals/heating.h"

#define UBRR_VALUE   (F_CPU / 16 / LINK_BAUD - 1)       /* 71: exact */
#define START        0xA5
#define MAX_PAYLOAD  48
#define PROTOCOL     1
#define RX_SIZE      64                 /* powers of two */
#define TX_SIZE      128

enum { HELLO = 0x01, STATUS, EVENT, ACK, VALUES, COUNTERS, RAW, MEMORY };
enum { MODULE = 0x81, COMMAND, SET, GET, CLOCK, DEBUG, TEXT };
enum { DONE, REFUSED, OUT_OF_RANGE, UNKNOWN, WRONG_LENGTH, BUSY, CHANGED_TO_FIT };
enum { WHY_OFF = 1, WHY_MENU = 3, WHY_DRINK, WHY_DRAIN, WHY_NOT_ALLOWED, WHY_LIMIT, WHY_DISMISSED };

/* What the module may change, so that a faulty one can't wear out the
 * EEPROM or the relays: BUDGET changes, one more every BUDGET_REFILL_MIN
 * minutes, and switching on or off at most every POWER_GAP_MS. Only a
 * change counts, writing the same value again is free.                    */
#define BUDGET            30
#define BUDGET_REFILL_MIN 30
#define POWER_GAP_MS      10000
#define TEA_MAX_S         30            /* hot water time the module may set */
static uint8_t  budget = BUDGET;
static uint16_t power_at;
static bool     power_used;

bool link_confirm(uint8_t key) { (void)key; return true; }

/* ---- Bytes in and out, in interrupts -------------------------------------- */

static volatile uint8_t rx[RX_SIZE], rx_head, rx_tail;
static volatile uint8_t tx[TX_SIZE], tx_head, tx_tail;
static volatile uint8_t errors;         /* for STATUS */

ISR(USART_RXC_vect)
{
    uint8_t status = UCSRA, byte = UDR;
    uint8_t next = (rx_head + 1) & (RX_SIZE - 1);
    if ((status & (_BV(FE) | _BV(DOR))) || next == rx_tail) { errors++; return; }
    rx[rx_head] = byte;
    rx_head = next;
}

ISR(USART_UDRE_vect)
{
    if (tx_tail == tx_head) { UCSRB &= ~_BV(UDRIE); return; }
    UDR = tx[tx_tail];
    tx_tail = (tx_tail + 1) & (TX_SIZE - 1);
}

void link_init(void)
{
    UBRRH = UBRR_VALUE >> 8;
    UBRRL = UBRR_VALUE & 0xFF;
    UCSRC = _BV(URSEL) | _BV(UCSZ1) | _BV(UCSZ0);       /* 8N1 */
    UCSRB = _BV(RXCIE) | _BV(RXEN) | _BV(TXEN);
    PORTD |= _BV(PD0);                  /* pull-up: an empty CN8 stays quiet */
}

/* ---- Frames out ------------------------------------------------------------ */

static uint8_t out[4 + MAX_PAYLOAD + 2], out_length, out_seq;
static bool    quiet;                   /* we hear ourselves: the jumper on CN8 */
static bool    testing;                 /* while quiet: one HELLO to see if it still is */
static bool    heard_self;
static uint8_t events_sent;

static void begin(uint8_t type)
{
    out[0] = START;
    out[2] = type;
    out[3] = out_seq;
    out_length = 4;
}
static void put8(uint8_t v)   { if (out_length < 4 + MAX_PAYLOAD) out[out_length++] = v; }
static void put16(uint16_t v) { put8(v); put8(v >> 8); }
static void put32(uint32_t v) { put16(v); put16(v >> 16); }

/* Never waits: a frame that doesn't fit in the buffer is dropped. */
static void send(void)
{
    if (quiet && !testing) return;
    out[1] = out_length - 4;
    uint16_t crc = 0xFFFF;
    for (uint8_t i = 1; i < out_length; i++) crc = _crc_ccitt_update(crc, out[i]);
    out[out_length++] = crc;
    out[out_length++] = crc >> 8;
    uint8_t room = (tx_tail - tx_head - 1) & (TX_SIZE - 1);
    if (room < out_length) return;
    for (uint8_t i = 0; i < out_length; i++) {
        tx[tx_head] = out[i];
        tx_head = (tx_head + 1) & (TX_SIZE - 1);
    }
    out_seq++;
    UCSRB |= _BV(UDRIE);
}

static uint8_t in_type, in_seq;         /* the frame being answered */

static void ack(uint8_t result, uint8_t why)
{
    begin(ACK);
    put8(in_seq);
    put8(in_type);
    put8(result);
    put8(why);
    send();
}

void link_event(uint8_t code, uint8_t arg, uint16_t value, uint16_t value2)
{
    events_sent++;                      /* also when dropped: the module sees the gap */
    begin(EVENT);
    put16(millis());
    put8(code);
    put8(arg);
    put16(value);
    put16(value2);
    send();
}

static void send_hello(void)
{
    begin(HELLO);
    put8(PROTOCOL);
    put8(FIRMWARE_MAJOR);
    put8(FIRMWARE_MINOR);
    put8(KEY_POWER);
    put8(1 | (SEPARATE_PID_GAINS ? 2 : 0));
    send();
}

/* ---- Settings, by id ------------------------------------------------------ */

/* Ids that are a menu item: stored through the menu code, so with the same
 * limits and side effects. Entry = edit item + 1, 0 = not a menu item.     */
#define STEAM_GAINS (SEPARATE_PID_GAINS ? 3 : 0)        /* 1.16: one set for both */
#define LAST_ID 47
static const uint8_t item_of[LAST_ID + 1] PROGMEM = {
    [1]  = EDIT_COFFEE_TEMP + 1,        [2]  = EDIT_STEAM_TEMP + 1,
    [3]  = EDIT_PREBREW + 1,
    [4]  = EDIT_PREBREW_TIMES + 1,      [5]  = EDIT_PREBREW_TIMES + 2,
    [6]  = EDIT_PREBREW_TIMES + 3,      [7]  = EDIT_PREBREW_TIMES + 4,
    [8]  = EDIT_PREBREW_TIMES + 5,      [9]  = EDIT_PREBREW_TIMES + 6,
    [10] = EDIT_PREBREW_TIMES + 7,      [11] = EDIT_PREBREW_TIMES + 8,
    [18] = EDIT_GAINS + 1,              [19] = EDIT_GAINS + 2,      [20] = EDIT_GAINS + 3,
    [21] = EDIT_GAINS + STEAM_GAINS + 1, [22] = EDIT_GAINS + STEAM_GAINS + 2,
    [23] = EDIT_GAINS + STEAM_GAINS + 3,
    [24] = EDIT_PID_BAND + 1,           [25] = EDIT_OFFSET + 1,
    [26] = EDIT_SHOT_TIMER + 1,
    [27] = EDIT_ON_HOUR + 1,            [28] = EDIT_ON_MINUTE + 1,
    [29] = EDIT_OFF_HOUR + 1,           [30] = EDIT_OFF_MINUTE + 1,
    [31] = EDIT_CLOSED_DAY + 1,         [32] = EDIT_CLOCK_FORMAT + 1,
    /* technician settings: 18-25 above and these are read only */
    [40] = EDIT_UNIT + 1,               [41] = EDIT_HEATING + 1,
    [42] = EDIT_TANK + 1,               [43] = EDIT_TEA_PUMP + 1,
    [44] = EDIT_SENSITIVITY + 1,        [45] = EDIT_SERVICE_CYCLES + 1,
    [46] = EDIT_FILTER_LITRES + 1,      [47] = EDIT_LANGUAGE + 1,
};
static uint8_t menu_item(uint8_t id) { return id <= LAST_ID ? pgm_read_byte(&item_of[id]) : 0; }
static bool read_only(uint8_t id)    { return (id >= 18 && id <= 25) || id >= 40; }

/* The taught values and the scale settings. A dose at most 1.5 times what
 * was last taught on the machine, hot water at most TEA_MAX_S: a faulty module
 * can't make the next drink much bigger than expected.                     */
static void *special(uint8_t id, uint16_t *min, uint16_t *max)
{
    *min = 0;
    if (id >= SETTING_DOSE && id < SETTING_DOSE + 5) {
        uint16_t taught = weights.taught[id - SETTING_DOSE];
        uint16_t most   = taught + taught / 2;
        *min = 1;
        *max = most < DOSE_CONTINUOUS ? most : DOSE_CONTINUOUS;
        return &doses.dose[id - SETTING_DOSE];
    }
    if (id == SETTING_TEA_TIME)                      { *min = 1; *max = TEA_MAX_S; return &doses.tea_seconds; }
    if (id >= SETTING_WEIGHT && id < SETTING_WEIGHT + 4) { *max = 1500; return &weights.weight[id - SETTING_WEIGHT]; }
    if (id == 38)                                    { *min = 100; *max = 200; return &weights.backup_percent; }
    if (id == SETTING_SCALE_ON)                      { *max = 1; return &weights.scale_on; }
    return 0;
}
static bool is_word(uint8_t id) { return id < SETTING_TEA_TIME || (id >= SETTING_WEIGHT && id < SETTING_WEIGHT + 4); }

static bool read_value(uint8_t id, uint16_t *value)
{
    uint8_t item = menu_item(id);
    if (item) { *value = menu_read_item(item - 1); return true; }
    uint16_t min, max;
    void *p = special(id, &min, &max);
    if (!p) return false;
    *value = is_word(id) ? *(uint16_t *)p : *(uint8_t *)p;
    return true;
}

static uint8_t store_value(uint8_t id, uint16_t value)
{
    uint8_t item = menu_item(id);
    uint16_t now;
    if (!read_value(id, &now)) return UNKNOWN;
    if (read_only(id))  return REFUSED;
    if (value == now)   return DONE;            /* nothing to write */
    if (!budget)        return BUSY;
    budget--;
    if (item) return menu_store_item(item - 1, value) ? DONE : (budget++, OUT_OF_RANGE);
    uint16_t min, max;
    void *p = special(id, &min, &max);
    bool weight = id >= SETTING_WEIGHT && id < SETTING_WEIGHT + 4;
    if (value < min || value > max || (weight && value && value < WEIGHT_TEACH_MIN)) { budget++; return OUT_OF_RANGE; }
    if (is_word(id)) *(uint16_t *)p = value;
    else             *(uint8_t *)p = value;
    settings_save_field(p, is_word(id) ? 2 : 1);
    return DONE;
}

void link_setting_changed(uint8_t id, uint16_t value) { link_event(EVENT_SETTING, id, value, 0); }

void link_item_changed(uint8_t edit_item)
{
    for (uint8_t id = 1; id <= LAST_ID; id++)
        if (menu_item(id) == edit_item + 1) { link_setting_changed(id, menu_read_item(edit_item)); return; }
}

/* ---- Answers ---------------------------------------------------------------- */

/* GET settings takes three frames: one per pass, each when there is room. */
static uint8_t values_next;             /* next id to send, 0 = done */

static uint8_t tx_room(void) { return (tx_tail - tx_head - 1) & (TX_SIZE - 1); }

static void send_values(void)
{
    begin(VALUES);
    uint8_t id = values_next;
    for (; id <= LAST_ID && out_length < 4 + 16 * 3; id++) {
        uint16_t v;
        if (read_value(id, &v)) { put8(id); put16(v); }
    }
    values_next = id > LAST_ID ? 0 : id;
    send();
}

static void send_counters(void)
{
    begin(COUNTERS);
    put32(counters.total_b);
    for (uint8_t i = 0; i < 5; i++) put16(counters.per_key[i]);
    put16(counters.tea);
    put32(settings.shots_since_service);
    put16(stored_litres_read());
    send();
}

static void send_raw(void)
{
    begin(RAW);
    put16(millis());
    put16(boiler_level_raw());
    put16(tank_level_raw());
    put16(temperature_raw(STEAM));
    put16(temperature_raw(COFFEE));
    put16(temperature_from_reading(STEAM, temperature_raw(STEAM)));
    put16(temperature_from_reading(COFFEE, temperature_raw(COFFEE)));
    put16(flow_pulses());
    put8(keypad_raw());
    put8(outputs_sent_relays());
    put8(outputs_sent_leds());
    const uint8_t *clock = rtc_registers();
    for (uint8_t i = 0; i < 7; i++) put8(clock[i]);
    put8(reset_cause);
    put8(eeprom_read_byte((uint8_t *)0x01));
    put8(eeprom_read_byte((uint8_t *)0x3F0));
    put16(loop_longest_ms);
    loop_longest_ms = 0;
    put16(stack_unused());
    send();
}

__attribute__((noinline)) static uint8_t outputs_now(void)
{
    static const uint8_t relay[6] PROGMEM = { RELAY_STEAM_HEATER, RELAY_PUMP, RELAY_BREW_VALVE,
                                              RELAY_TEA_VALVE, RELAY_FILL_VALVE, RELAY_MACHINE_ON };
    uint8_t o = coffee_heater_is_on();
    for (uint8_t i = 0; i < 6; i++)
        if (relay_is_on(pgm_read_byte(&relay[i]))) o |= 2 << i;
    return o;
}

static uint16_t module_at;
static bool     module_seen;
static bool module_present(void) { return module_seen && (uint16_t)(millis() - module_at) < SCALE_TIMEOUT_MS; }

__attribute__((noinline)) static uint8_t status_flags(void)
{
    return (module_present()    ? 0x01 : 0) | (scale_live()     ? 0x02 : 0)
         | (settings.fahrenheit ? 0x04 : 0) | (!alarm_active(ALARM_CLOCK_INVALID) ? 0x08 : 0)
         | (boiler_probe_wet()  ? 0x10 : 0) | (tank_probe_wet() ? 0x20 : 0)
         | (heating_blocked()   ? 0x40 : 0) | (menu_active()    ? 0x80 : 0);
}

__attribute__((noinline)) static uint8_t status_activity(void)
{
    return (tea_running() ? 1 : 0) | (warmup_shown() ? 2 : 0) | (question_key() ? 4 : 0)
         | (weights.scale_on ? 8 : 0) | (uint8_t)(drain_phase() << 4);
}

static void build_status(void)
{
    begin(STATUS);
    put16(millis());
    put8(machine_state());
    put8(status_flags());
    put8(brew_phase());
    put8(status_activity());
    put16(temperature(COFFEE));
    put16(temperature(STEAM));
    put16(settings.setpoint[COFFEE]);
    put16(settings.setpoint[STEAM]);
    put8(heating_output(COFFEE));
    put8(heating_output(STEAM));
    put8(outputs_now());
    put8(~outputs_sent_leds() & 0x3F);
    put16(alarms);
    put8(brew_seconds());
    put16(brew_pulses());
    put8(brew_limit());
    put16(scale_in_cup());
    put16(brew_target_weight());
    put16(warmup_seconds_left());
    put8(clock_now.hour);
    put8(clock_now.minute);
    put8(clock_now.weekday);
    put8(events_sent);
    put8(errors);
    put8(brew_end_reason());
    put8(text_visible());
}

/* ---- Frames in ---------------------------------------------------------------- */

static uint8_t why_not(bool for_power)
{
    if (!machine_started()) return WHY_OFF;
    if (drain_active())     return WHY_DRAIN;
    if (menu_active())      return WHY_MENU;
    if (!for_power && !drinks_idle()) return WHY_DRINK;
    return 0;
}

static void command(uint8_t code)
{
    uint8_t why = code <= 2 ? why_not(true) : 0;
    if (why) { ack(REFUSED, why); return; }
    bool power  = (code == 1 && !machine_is_on()) || (code == 2 && machine_is_on());
    bool writes = power || code == 4 || code == 5;
    bool too_soon = power && power_used && (uint16_t)(millis() - power_at) < POWER_GAP_MS;
    if (writes && (!budget || too_soon)) { ack(BUSY, WHY_LIMIT); return; }
    if (writes) budget--;
    if (power) { power_at = millis(); power_used = true; power_cause = POWER_BY_MODULE; }
    switch (code) {
    case 1: if (power) machine_power_on();  break;
    case 2: if (power) machine_power_off(); break;
    case 3: if (brew_running()) brew_stop_by_module();
            if (tea_running())  tea_stop();
            break;
    case 4: statistics_reset_filter();  break;
    case 5: statistics_reset_service(); break;
    case 6: send_hello(); return;
    default: ack(UNKNOWN, 0); return;
    }
    ack(DONE, 0);
}

static void handle(const uint8_t *p, uint8_t n)
{
    if (in_type < 0x80) {               /* one of our own: the jumper on CN8 */
        quiet = heard_self = true;
        return;
    }
    quiet = false;
    module_at = millis();
    module_seen = true;
    uint8_t need = in_type == MODULE || in_type == SET || in_type == CLOCK || in_type == TEXT ? 3
                 : in_type == COMMAND || in_type == GET || in_type == DEBUG ? 1 : 0;
    if (n < need) { ack(WRONG_LENGTH, 0); return; }
    uint16_t word = p[1] | p[2] << 8;   /* where it applies */
    switch (in_type) {
    case MODULE:
        scale_receive(p[0], (int16_t)word);
        break;
    case COMMAND:
        command(p[0]);
        break;
    case SET: {
        uint8_t why = why_not(false);
        if (why == WHY_DRINK) { ack(BUSY, why); break; }
        if (why)              { ack(REFUSED, why); break; }
        uint8_t result = store_value(p[0], word);
        ack(result, result == REFUSED ? WHY_NOT_ALLOWED : result == BUSY ? WHY_LIMIT : 0);
        break;
    }
    case GET:
        if (p[0] == 1)      values_next = 1;
        else if (p[0] == 2) send_counters();
        else if (p[0] == 3) send_hello();
        else                ack(UNKNOWN, 0);
        break;
    case CLOCK:
        if (p[0] > 23 || p[1] > 59 || p[2] < 1 || p[2] > 7) { ack(OUT_OF_RANGE, 0); break; }
        rtc_set(p[0], p[1], p[2]);
        if (n >= 4 && p[3] <= 59) rtc_set_second(p[3]);      /* to the second, from the internet */
        ack(DONE, 0);
        break;
    case DEBUG:
        if (p[0] == 1) { send_raw(); break; }
        if (p[0] == 2 && n >= 4) {
            uint8_t length = p[3];
            if (length < 1 || length > 32 || word + length > 1024) { ack(OUT_OF_RANGE, 0); break; }
            begin(MEMORY);
            put16(word);
            for (uint8_t i = 0; i < length; i++) put8(eeprom_read_byte((uint8_t *)(word + i)));
            send();
            break;
        }
        ack(p[0] == 2 ? WRONG_LENGTH : UNKNOWN, 0);
        break;
    case TEXT: {
        uint8_t shown = text_set(p[0], word, p + 3, n - 3);
        if (shown == TEXT_REFUSED) ack(REFUSED, WHY_DISMISSED);
        else                       ack(shown == TEXT_FITTED ? CHANGED_TO_FIT : DONE, 0);
        break;
    }
    }
}

static uint8_t in[4 + MAX_PAYLOAD + 2], in_count;

static void receive_byte(uint8_t byte)
{
    if (in_count == 0 && byte != START) return;
    if (in_count == 1 && byte > MAX_PAYLOAD) { in_count = 0; errors++; return; }
    in[in_count++] = byte;
    if (in_count < 6 || in_count < in[1] + 6) return;
    in_count = 0;
    uint8_t end = in[1] + 4;
    uint16_t crc = 0xFFFF;
    for (uint8_t i = 1; i < end; i++) crc = _crc_ccitt_update(crc, in[i]);
    if ((uint16_t)(in[end] | in[end + 1] << 8) != crc) { errors++; return; }
    in_type = in[2];
    in_seq  = in[3];
    handle(in + 4, in[1]);
}

/* ---- What the machine reports by itself ---------------------------------------- */

static uint8_t  held_before, drain_before;
static uint16_t alarms_before;
static bool     on_before, tea_before, started_before;
static uint16_t tea_since;

static void report_changes(void)
{
    if (!machine_started()) return;
    if (!started_before) {              /* power-up: on, or standby */
        started_before = true;
        on_before = machine_is_on();
        if (on_before) link_event(EVENT_ON, POWER_AT_START, 0, 0);
        power_cause = POWER_BY_KEY;
    }
    if (machine_is_on() != on_before) {
        on_before = machine_is_on();
        link_event(on_before ? EVENT_ON : EVENT_OFF, power_cause, 0, 0);
        power_cause = POWER_BY_KEY;
    }
    uint8_t held = 0;
    for (uint8_t key = 1; key <= KEY_COUNT; key++) if (key_held(key)) held |= 1 << (key - 1);
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (held & ~held_before & (1 << (key - 1))) link_event(EVENT_KEY, key, 0, 0);
    held_before = held;

    uint16_t changed = alarms ^ alarms_before;
    for (uint8_t bit = 0; bit < 16; bit++)
        if (changed & (1U << bit)) link_event(alarms & (1U << bit) ? EVENT_ALARM_ON : EVENT_ALARM_OFF, bit, 0, 0);
    alarms_before = alarms;

    if (tea_running() != tea_before) {
        tea_before = tea_running();
        if (tea_before) { tea_since = millis(); link_event(EVENT_TEA_START, 0, doses.tea_seconds, 0); }
        else            link_event(EVENT_TEA_END, 0, (uint16_t)(millis() - tea_since) / 1000, 0);
    }
    if (drain_phase() != drain_before) {
        drain_before = drain_phase();
        link_event(EVENT_DRAIN, drain_before, 0, 0);
    }
}

/* What makes a STATUS go out at once: state, flags, phase, outputs, alarms.
 * Only these few are looked at every 10 ms; the whole STATUS only to send. */
static void status_signature(uint8_t *s)
{
    s[0] = machine_state();
    s[1] = status_flags();
    s[2] = brew_phase();
    s[3] = status_activity();
    s[4] = outputs_now();
    s[5] = alarms;
    s[6] = alarms >> 8;
}

void link_update(void)
{
    static uint16_t status_at, test_at, minute_at;
    static uint8_t  budget_minutes;
    static uint8_t  last[7];
    static bool     hello_done, was_quiet;

    while (rx_tail != rx_head) {
        uint8_t byte = rx[rx_tail];
        rx_tail = (rx_tail + 1) & (RX_SIZE - 1);
        receive_byte(byte);
    }
    uint16_t now = millis();
    static uint16_t checked_at;
    if ((uint16_t)(now - checked_at) < 10) return;  /* the rest: every 10 ms is plenty */
    checked_at = now;

    /* Quiet: every 10 s one HELLO. Back to normal when it does not come
     * back within 0.5 s, or as soon as a module speaks.                    */
    if (quiet) {
        if (!was_quiet) { was_quiet = true; testing = false; test_at = now; }
        if (!testing && (uint16_t)(now - test_at) >= 10000) {
            heard_self = false;
            testing = true;
            test_at = now;
            send_hello();
        } else if (testing && (uint16_t)(now - test_at) >= 500) {
            testing = false;
            test_at = now;
            if (!heard_self) quiet = false;     /* the jumper is gone */
        }
        if (quiet) return;
    }
    was_quiet = false;

    if ((uint16_t)(now - minute_at) >= 60000) {     /* the change budget refills */
        minute_at += 60000;
        if (++budget_minutes >= BUDGET_REFILL_MIN) {
            budget_minutes = 0;
            if (budget < BUDGET) budget++;
        }
    }
    if (!hello_done) { hello_done = true; send_hello(); }
    if (values_next && tx_room() >= 4 + MAX_PAYLOAD + 2) send_values();
    report_changes();

    uint8_t signature[sizeof last];
    status_signature(signature);
    bool changed = memcmp(signature, last, sizeof last) != 0;
    uint16_t every = drinks_idle() ? 1000 : 200;
    uint16_t since = now - status_at;
    if ((changed && since >= 50) || since >= every) {
        memcpy(last, signature, sizeof last);
        status_at = now;
        build_status();
        send();
    }
}
#endif
