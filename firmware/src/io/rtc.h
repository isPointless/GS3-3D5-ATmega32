/* rtc.h - M41T56 clock chip: time, weekday and a little battery memory. */
#ifndef RTC_H
#define RTC_H
#include <stdint.h>
#include <stdbool.h>

#define RTC_NVRAM_PULSES 8

typedef struct { uint8_t second, minute, hour, weekday, date, month, year; } clock_time_t;
extern clock_time_t clock_now;

void rtc_poll(void);                    /* read the chip, every 0.1 s       */
bool rtc_minute_changed(void);          /* true once, then clock_now is new */
void rtc_decode(void);
void rtc_set_default_time(void);
void rtc_set(uint8_t hour, uint8_t minute, uint8_t weekday);   /* seconds keep running */
void rtc_set_second(uint8_t second);

const uint8_t *rtc_registers(void);     /* the 7 registers as last read */
uint16_t rtc_read_word(uint8_t address);
void     rtc_write_word(uint8_t address, uint16_t value);
#endif
