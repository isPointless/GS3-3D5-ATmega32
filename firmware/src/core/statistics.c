/* statistics.c - see statistics.h. */
#include "config.h"
#include "core/statistics.h"
#include "core/settings.h"
#include "vitals/alarms.h"
#include "io/flow.h"
#include "io/rtc.h"
#include "core/tea.h"

#define PULSES_PER_LITRE 2000
#define COUNTER_LIMIT    999999UL
#define KEY_LIMIT        65500U

static uint16_t litres;                 /* since last filter change */
static uint16_t pulses;                 /* part of a litre, kept in the clock chip */

#define SAVE(field) settings_save_field(&(field), sizeof(field))

void statistics_load(void)
{
    litres = stored_litres_read();
    pulses = rtc_read_word(RTC_NVRAM_PULSES);
    if (CHECK_ALL_SETTINGS && pulses >= PULSES_PER_LITRE) pulses = 0;   /* clock battery was empty */
}

void statistics_count_shot(uint8_t key)
{
    uint16_t *per_key = &counters.per_key[key - 1];
    if (*per_key < KEY_LIMIT) {
        (*per_key)++;
        settings_save_field(per_key, sizeof *per_key);
    }
    if (counters.total_b < COUNTER_LIMIT)            { counters.total_b++; SAVE(counters.total_b); }
    if (settings.shots_since_service < COUNTER_LIMIT) { settings.shots_since_service++; SAVE(settings.shots_since_service); }
    if (counters.total_a < COUNTER_LIMIT)            { counters.total_a++; SAVE(counters.total_a); }
}

void statistics_count_tea(void)
{
    counters.tea++;
    SAVE(counters.tea);
    settings.shots_since_service = (settings.shots_since_service + 1) % COUNTER_LIMIT;
    SAVE(settings.shots_since_service);
}

void statistics_check_filter(void)
{
    if (settings.filter_litres && litres >= settings.filter_litres)
        alarm_set(ALARM_FILTER);
}

static void count_water(void)
{
    uint16_t new_pulses = flow_take_total();
    if (new_pulses == 0) return;
    pulses += new_pulses;
    if (pulses >= PULSES_PER_LITRE) {
        litres += pulses / PULSES_PER_LITRE;
        pulses %= PULSES_PER_LITRE;
        stored_litres_write(litres);
        statistics_check_filter();
    }
    rtc_write_word(RTC_NVRAM_PULSES, pulses);
}

void statistics_update(void)
{
    if (settings.filter_litres && drinks_idle()) count_water();
    if (settings.service_shots_x100 &&
        settings.shots_since_service >= settings.service_shots_x100 * 100UL)
        alarm_set(ALARM_SERVICE);
}

void statistics_reset_service(void)
{
    settings.shots_since_service = 0;
    SAVE(settings.shots_since_service);
    alarm_clear(ALARM_SERVICE);
}

void statistics_reset_filter(void)
{
    litres = pulses = 0;
    rtc_write_word(RTC_NVRAM_PULSES, 0);
    stored_litres_write(0);
    alarm_clear(ALARM_FILTER);
}
