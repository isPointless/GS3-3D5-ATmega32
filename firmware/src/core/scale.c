/* scale.c - see scale.h. */
#include "config.h"
#include "core/scale.h"
#include "core/settings.h"
#include "app/notice.h"
#include "io/timing.h"
#include "rs232/link.h"

static int16_t  reading;                /* latest, 0.1 g */
static int32_t  start;                  /* reading - start = weight in the cup */
static uint16_t received_at;
static bool     live, weighing;

/* After a gap (scale just connected, or back after a drop-out) the change
 * since the last reading is unknown: treated as a bump.                   */
void scale_receive(uint8_t flags, int16_t now)
{
    bool fresh = live && (uint16_t)(millis() - received_at) < SCALE_TIMEOUT_MS;
    received_at = millis();
    live = flags & 1;
    if (!live) return;
    int32_t step = (int32_t)now - reading;
    int32_t cup  = (int32_t)reading - start;
    if (!fresh || step > WEIGHT_BUMP || step < -WEIGHT_BUMP) start = (int32_t)now - cup;   /* cup stays */
    reading = now;
}

bool scale_live(void)
{
    return weights.scale_on && live && (uint16_t)(millis() - received_at) < SCALE_TIMEOUT_MS;
}

void scale_shot_start(void)
{
    start = reading;
    weighing = true;
}

int16_t scale_in_cup(void)
{
    if (!weighing || !scale_live()) return 0;
    int32_t w = (int32_t)reading - start;
    return w < 0 ? 0 : w > 30000 ? 30000 : (int16_t)w;
}

void scale_toggle(void)
{
    weights.scale_on = !weights.scale_on;
    settings_save_field(&weights.scale_on, 1);
    notice_show(weights.scale_on ? NOTICE_SCALE_ON : NOTICE_SCALE_OFF);
    link_setting_changed(SETTING_SCALE_ON, weights.scale_on);
}
