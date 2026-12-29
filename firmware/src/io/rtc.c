/* rtc.c - software I2C on PA4 (data) and PD7 (clock). */
#include <util/delay.h>
#include <string.h>
#include "config.h"
#include "io/board.h"
#include "io/rtc.h"
#include "vitals/alarms.h"

#define CHIP_WRITE 0xD0
#define CHIP_READ  0xD1

clock_time_t clock_now;
static uint8_t raw[7];                  /* BCD registers 0-6 */
const uint8_t *rtc_registers(void) { return raw; }

static void bus_wait(void) { _delay_us(4); }
static void scl(bool high) { if (high) PORTD |= _BV(RTC_SCL); else PORTD &= ~_BV(RTC_SCL); bus_wait(); }

static void sda(bool high)              /* open drain: release or pull low */
{
    PORTA &= ~_BV(RTC_SDA);
    if (high) DDRA &= ~_BV(RTC_SDA); else DDRA |= _BV(RTC_SDA);
    bus_wait();
}
static bool sda_read(void) { return (PINA & _BV(RTC_SDA)) != 0; }

static void bus_start(void) { sda(true); scl(true); sda(false); scl(false); }
static void bus_stop(void)  { sda(false); scl(true); sda(true); }

static bool bus_write(uint8_t value)
{
    for (uint8_t bit = 0x80; bit; bit >>= 1) { sda(value & bit); scl(true); scl(false); }
    sda(true);
    scl(true);
    bool acknowledged = !sda_read();
    scl(false);
    return acknowledged;
}

static uint8_t bus_read(bool more)
{
    uint8_t value = 0;
    sda(true);
    for (uint8_t i = 0; i < 8; i++) {
        scl(true);
        value = (value << 1) | sda_read();
        scl(false);
    }
    sda(!more);
    scl(true);
    scl(false);
    sda(true);
    return value;
}

static bool chip_read(uint8_t address, uint8_t *data, uint8_t count)
{
    bus_start();
    bool ok = bus_write(CHIP_WRITE) && bus_write(address);
    if (ok) {
        bus_start();
        ok = bus_write(CHIP_READ);
        if (ok) while (count--) *data++ = bus_read(count != 0);
    }
    bus_stop();
    return ok;
}

static void chip_write(uint8_t address, const uint8_t *data, uint8_t count)
{
    bus_start();
    bool ok = bus_write(CHIP_WRITE) && bus_write(address);
    while (ok && count--) ok = bus_write(*data++);
    bus_stop();
}

static uint8_t from_bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t to_bcd(uint8_t v)   { return ((v / 10) << 4) | (v % 10); }

static uint8_t checked(uint8_t value, uint8_t min, uint8_t max, uint8_t fallback)
{
    if (value >= min && value <= max) return value;
    alarm_set(ALARM_CLOCK_INVALID);
    return fallback;
}

void rtc_decode(void)
{
    clock_now.second  = checked(from_bcd(raw[0] & 0x7F), 0, 59, 0);
    clock_now.minute  = checked(from_bcd(raw[1] & 0x7F), 0, 59, 0);
    clock_now.hour    = checked(from_bcd(raw[2] & 0x3F), 0, 23, 8);
    clock_now.weekday = checked(from_bcd(raw[3] & 0x07), 1, 7, 7);
    clock_now.date    = checked(from_bcd(raw[4] & 0x3F), 1, 31, 1);
    clock_now.month   = checked(from_bcd(raw[5] & 0x3F), 1, 12, 1);
    clock_now.year    = checked(from_bcd(raw[6]),        0, 99, 1);
}

#if CHECK_CLOCK_RUNS
/* The time is only used while the clock proves that it works: the seconds must
 * change at least every 5 s, and hour, minute and day must be the same in two
 * readings in a row. A clock with an empty battery, a stopped crystal or a bad
 * connection can then never switch the machine on or off.                  */
#define STILL_LIMIT 50                  /* readings, 0.1 s each */

static bool running, was_running;

static bool bcd_ok(uint8_t v, uint8_t max) { return (v & 0x0F) <= 9 && from_bcd(v) <= max; }

static bool time_ok(const uint8_t *r)   /* bit 7 of the seconds = clock stopped */
{
    return !(r[0] & 0x80) && bcd_ok(r[0], 59) && bcd_ok(r[1] & 0x7F, 59)
        && bcd_ok(r[2] & 0x3F, 23) && (r[3] & 0x07) >= 1;
}

void rtc_poll(void)
{
    static uint8_t previous[7];
    static uint8_t still;
    uint8_t fresh[7] = { 0 };
    bool ok = chip_read(0, fresh, sizeof fresh) && time_ok(fresh);

    if (ok && fresh[0] != previous[0])  still = 0;
    else if (still < STILL_LIMIT)       still++;
    bool twice = memcmp(&fresh[1], &previous[1], 3) == 0;
    memcpy(previous, fresh, sizeof fresh);

    if (still >= STILL_LIMIT) {
        running = false;
        alarm_set(ALARM_CLOCK_INVALID);
    } else if (ok && twice) {
        memcpy(raw, fresh, sizeof raw);
        if (!running) {
            /* After an interruption clock_now stays old, so that an on or off
             * time in the current minute is still seen.                     */
            if (!was_running) rtc_decode();
            running = was_running = true;
            alarm_clear(ALARM_CLOCK_INVALID);
        }
    } else if (!running) {
        memcpy(raw, fresh, sizeof raw);         /* start-up: rtc_decode() repairs it */
    }
}
#else
static const bool running = true;
void rtc_poll(void) { chip_read(0, raw, sizeof raw); }
#endif

bool rtc_minute_changed(void)
{
    if (!running) return false;
    if (from_bcd(raw[1] & 0x7F) == clock_now.minute) return false;
    rtc_decode();
    return true;
}

/* Writes every register, so a chip that lost its power gets valid values and
 * starts running again (the stop bit in the seconds is cleared).           */
static void write_clock(void)
{
    raw[0] = to_bcd(clock_now.second);  raw[1] = to_bcd(clock_now.minute);
    raw[2] = to_bcd(clock_now.hour);    raw[3] = to_bcd(clock_now.weekday);
    raw[4] = to_bcd(clock_now.date);    raw[5] = to_bcd(clock_now.month);
    raw[6] = to_bcd(clock_now.year);
    chip_write(0, raw, sizeof raw);
}

void rtc_set(uint8_t hour, uint8_t minute, uint8_t weekday)
{
    rtc_poll();
    rtc_decode();                       /* for the seconds and the date */
    clock_now.hour    = hour;
    clock_now.minute  = minute;
    clock_now.weekday = weekday;
    write_clock();
    alarm_clear(ALARM_CLOCK_INVALID);
}

void rtc_set_second(uint8_t second)     /* after rtc_set, for a time from the internet */
{
    clock_now.second = second;
    write_clock();
}

void rtc_set_default_time(void)
{
    static const clock_time_t start = { 0, 0, 8, 7, 1, 1, 1 };
    uint8_t control;
    clock_now = start;
    write_clock();
    if (chip_read(7, &control, 1)) {
        control = (control & 0xE0) | 0x40;          /* no speed correction */
        chip_write(7, &control, 1);
    }
}

uint16_t rtc_read_word(uint8_t address)
{
    uint8_t b[2] = { 0, 0 };
    chip_read(address, b, 2);
    return b[0] | (uint16_t)b[1] << 8;
}

void rtc_write_word(uint8_t address, uint16_t value)
{
    uint8_t b[2] = { value & 0xFF, value >> 8 };
    chip_write(address, b, 2);
}
