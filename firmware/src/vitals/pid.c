/* pid.c - the error is a percentage of the PID band, so gains mean the same
 * at any temperature. Outside the band the heater is simply on or off.     */
#include <math.h>
#include <stdlib.h>
#include "config.h"
#include "vitals/pid.h"
#include "core/settings.h"

typedef struct { float kp, ki, kd; } gains_t;
typedef struct { float integral, previous; } history_t;

static gains_t   gains[2];
static history_t history[2];

void pid_load_gains(void)
{
    for (uint8_t b = COFFEE; b <= STEAM; b++) {
#if SEPARATE_PID_GAINS
        uint8_t source = b;
#else
        uint8_t source = STEAM;         /* 1.16 uses the steam gains for both */
#endif
        gains[b].kp = settings.kp[source] / 10.0f;
        gains[b].ki = settings.ki[source] / 100.0f;
        gains[b].kd = settings.kd[source] / 10.0f;
        history[b].integral = history[b].previous = 0;
    }
}

static float clamp(float x, float low, float high)
{
    return x < low ? low : x > high ? high : x;
}

uint8_t pid_on_time(uint8_t boiler, uint16_t setpoint, uint16_t measured, uint8_t window)
{
    history_t *h = &history[boiler];
    const gains_t *g = &gains[boiler];
    float error = (float)setpoint - (float)measured;

    if (fabsf(error) > settings.pid_band) {
        h->integral = h->previous = 0;
        return error < 0 ? 0 : window;
    }
    float e        = error * 100.0f / settings.pid_band;
    float integral = h->integral + e;
    float power    = e * g->kp + integral * g->ki + (e - h->previous) * g->kd;
    h->previous = e;
    h->integral = clamp(integral, -100.0f, 100.0f);

    uint16_t scaled = clamp(power, 0.0f, 100.0f) * window;    /* percent x ticks */
    uint8_t  ticks  = scaled / 100;
    if (scaled % 100 >= 5) ticks++;                           /* round up */
    return ticks;
}
