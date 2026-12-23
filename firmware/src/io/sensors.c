/* sensors.c - see sensors.h. */
#include "config.h"
#include "io/board.h"
#include "io/sensors.h"
#include "core/settings.h"
#include "vitals/alarms.h"
#include "io/timing.h"
#include "io/temperature.h"

#define ADC_ON    (_BV(ADEN) | _BV(ADPS2) | _BV(ADPS0))     /* clock / 32 */
#define SAMPLE_MS 6                      /* one input per 6 ms, all in 24 ms */

/* Level probes: a LOW reading means water touches the probe. The same
 * threshold is used for tank and boiler.                                   */
static uint16_t wet_threshold(void)
{
    switch (settings.probe_sensitivity) {
    case PROBE_LOW:  return 245;         /* 1.20 V */
    case PROBE_HIGH: return 485;         /* 2.37 V */
    default:         return 367;         /* 1.79 V */
    }
}

#define PROBE_FAULT_DELAY SECONDS(PROBE_FAULT_DELAY_S)
_Static_assert(PROBE_FAULT_DELAY_S <= 25, "timer is one byte");

/* Running average: new = (old * (n-1) + sample) / n, keeping the remainder */
typedef struct { uint16_t average; uint8_t remainder; } filter_t;

static filter_t boiler_level, tank_level;
static filter_t temp_reading[2];
static uint16_t temp_value[2];
static uint8_t  low_timer[2], high_timer[2];

static void filter_add(filter_t *f, uint16_t sample, uint8_t shift)
{
    uint8_t  n   = 1 << shift;
    uint16_t sum = f->average * (n - 1) + sample + f->remainder;
    f->average   = sum >> shift;
    f->remainder = sum & (n - 1);
}

void sensors_init(void)
{
    ADMUX  = ADC_BOILER_LEVEL;
    ADCSRA = ADC_ON;
}

static void store_temperature(uint8_t boiler, uint16_t sample)
{
    filter_t *f = &temp_reading[boiler];
    filter_add(f, sample, 4);
    if (f->average > READING_LAST) f->average = READING_LAST;
    temp_value[boiler] = to_display_unit(temperature_from_reading(boiler, f->average));
}

void sensors_poll(void)
{
    static uint16_t last;
    static uint8_t  input;
    uint16_t now = millis();
    if ((uint16_t)(now - last) < SAMPLE_MS) return;
    last = now;

    ADCSRA = ADC_ON | _BV(ADSC);                      /* rewritten against noise */
    while (ADCSRA & _BV(ADSC)) { }                    /* 40 microseconds */
    uint16_t sample = ADC;

    switch (input) {
    case ADC_BOILER_LEVEL: filter_add(&boiler_level, sample, 3); break;
    case ADC_TANK_LEVEL:   filter_add(&tank_level,   sample, 3); break;
    case ADC_STEAM_TEMP:   store_temperature(STEAM,  sample);    break;
    case ADC_COFFEE_TEMP:  store_temperature(COFFEE, sample);    break;
    }
    input = (input + 1) & 3;
    ADMUX = input;                    /* settles during the next 6 ms */
}

void sensors_tick(void)
{
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
        COUNT_DOWN(low_timer[b]);
        COUNT_DOWN(high_timer[b]);
    }
}

bool boiler_probe_wet(void)           { return boiler_level.average <= wet_threshold(); }
bool tank_probe_wet(void)             { return tank_level.average   <= wet_threshold(); }
uint16_t temperature(uint8_t boiler)  { return temp_value[boiler]; }

uint16_t temperature_raw(uint8_t boiler) { return temp_reading[boiler].average; }
uint16_t boiler_level_raw(void)          { return boiler_level.average; }
uint16_t tank_level_raw(void)            { return tank_level.average; }

void sensors_restart_coffee_probe_check(void)
{
    low_timer[COFFEE] = high_timer[COFFEE] = PROBE_FAULT_DELAY;
}

static void check_fault(bool faulty, uint8_t *timer, uint16_t alarm)
{
    if (!faulty) {
        *timer = PROBE_FAULT_DELAY;
        alarm_clear(alarm);
    } else if (*timer == 0) {
        alarm_set(alarm);
    }
}

void sensors_check_probes(void)
{
    static const uint16_t low_alarm[2]  = { ALARM_COFFEE_LOW,  ALARM_STEAM_LOW };
    static const uint16_t high_alarm[2] = { ALARM_COFFEE_HIGH, ALARM_STEAM_HIGH };
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
        uint16_t reading = temp_reading[b].average;
        check_fault(reading < PROBE_READING_MIN, &low_timer[b],  low_alarm[b]);
        check_fault(reading > PROBE_READING_MAX, &high_timer[b], high_alarm[b]);
    }
}
