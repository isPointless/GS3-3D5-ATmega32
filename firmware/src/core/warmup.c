/* warmup.c - see warmup.h. */
#include "config.h"
#include "core/settings.h"
#include "core/warmup.h"
#include "io/keypad.h"
#include "io/sensors.h"
#include "vitals/heating.h"

static enum { OFF, HEATING, SHOWN } phase;
static uint16_t seconds;

void warmup_start(void)
{
    bool cold = temperature(COFFEE) < to_display_unit(WARMUP_COLD);
    phase = WARMUP_TIMER_S && cold ? HEATING : OFF;
}

void warmup_stop(void)              { phase = OFF; }
bool warmup_shown(void)             { return WARMUP_TIMER_S && phase == SHOWN; }
uint16_t warmup_seconds_left(void)  { return seconds; }

void warmup_second(void)
{
    if (warmup_shown() && seconds) seconds--;
}

void warmup_update(void)
{
    if (phase == HEATING && heating_coffee_ready()) {
        phase = SHOWN;
        seconds = WARMUP_TIMER_S;
    }
    if (!warmup_shown()) return;
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key_fresh(key)) phase = OFF;
}
