/* scale.c - see scale.h. */
#include "config.h"
#include "core/scale.h"
#include "core/settings.h"
#include "app/notice.h"
#include "io/timing.h"
#include "rs232/link.h"

static int16_t  reading;                /* latest, 0.1 g */
static int16_t  start;                  /* what the scale read at the start of the shot */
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
    if (!fresh || step > WEIGHT_BUMP || step < -WEIGHT_BUMP) start += (int16_t)step;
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
    int16_t w = reading - start;
    return w > 0 ? w : 0;
}

void scale_toggle(void)
{
    weights.scale_on = !weights.scale_on;
    settings_save_field(&weights.scale_on, 1);
    notice_show(weights.scale_on ? NOTICE_SCALE_ON : NOTICE_SCALE_OFF);
    link_setting_changed(SETTING_SCALE_ON, weights.scale_on);
}
