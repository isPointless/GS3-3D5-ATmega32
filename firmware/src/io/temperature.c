/* temperature.c - see temperature.h.
 *
 * The probes are PT1000: platinum, 1000 ohm at 0 C. Their resistance is fixed
 * by the standard IEC 60751:
 *     R = R0 (1 + A T + B T^2)         for 0 to 850 C
 * Solved for T this gives the exact temperature.
 *
 * The board turns resistance into a voltage. No standard covers that part, so
 * it is described by the readings at two known resistances (config.h) and one
 * load that bends the line slightly. docs/sensor-circuits.md explains how
 * these were found and how to check them with two resistors.               */
#include "config.h"
#include "core/settings.h"
#include "io/temperature.h"

#if PT1000_FORMULA
#include <math.h>

#define PT_R0  1000.0f
#define PT_A   3.9083e-3f
#define PT_B  -5.775e-7f

/* The part of a divider: r / (r + load). The reading is a straight line of it. */
#define PART(r) ((r) / ((r) + PROBE_LOAD_OHM))

static float resistance(uint8_t boiler, uint16_t reading)
{
    float low  = boiler == COFFEE ? COFFEE_READING_1000_OHM : STEAM_READING_1000_OHM;
    float high = boiler == COFFEE ? COFFEE_READING_1500_OHM : STEAM_READING_1500_OHM;
    float part = PART(1000.0f) + (reading - low) * (PART(1500.0f) - PART(1000.0f)) / (high - low);
    return PROBE_LOAD_OHM * part / (1.0f - part);
}

uint16_t temperature_from_reading(uint8_t boiler, uint16_t reading)
{
    float ratio = resistance(boiler, reading) / PT_R0;
    if (ratio <= 1.0f) return 0;                          /* 0 C or colder */
    float celsius = (sqrtf(PT_A * PT_A - 4.0f * PT_B * (1.0f - ratio)) - PT_A) / (2.0f * PT_B);
    return (uint16_t)(celsius * 10.0f + 0.5f);
}

#else
#if !__has_include("io/temperature_table.h")
#error "PT1000_FORMULA 0 needs temperature_table.h with the table of 1.16. It is not in this repository (not ours to share)."
#endif
#include "io/temperature_table.h"
_Static_assert(READING_LAST == TEMPERATURE_TABLE_LAST, "table length");

uint16_t temperature_from_reading(uint8_t boiler, uint16_t reading)
{
    (void)boiler;
    return pgm_read_word(&temperature_table[reading]);
}
#endif
