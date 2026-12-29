/* leds.c - see leds.h. A set bit means dark. */
#include "display/leds.h"
#include "vitals/alarms.h"
#include "core/brew.h"
#include "core/drain.h"
#include "vitals/heating.h"
#include "io/keypad.h"
#include "app/machine.h"
#include "app/menu.h"
#include "io/outputs.h"
#include "core/tea.h"
#include "io/timing.h"
#include "app/notice.h"

static uint8_t dark;
static void light(uint8_t mask, bool lit) { if (lit) dark &= ~mask; else dark |= mask; }

static void show_drinks(void)
{
    if (drinks_idle()) {
        if (machine_is_on() && heating_coffee_ready()) light(LEDS_ALL & 0x3F, true);
        return;
    }
    if (brew_phase() >= BREW_CLEAN_ON) light(LED(1) | LED(5), blink_slow < 5);
    else if (brew_running() && brew_active_key()) light(LED(brew_active_key()), true);
    if (tea_running()) light(LED(KEY_TEA), true);
}

static void show_teach_mode(void)
{
    if (drinks_idle()) {                          /* lit = still to be taught */
        for (uint8_t key = 1; key <= 4; key++) light(LED(key), !taught[key - 1]);
        light(LED(KEY_TEA), !taught[4]);
        light(LED(KEY_FN), blink_slow < 5);
    } else {
        light(LED(KEY_FN), true);
    }
}

static void show_alarms(void)
{
    bool on_phase = blink_fast < 2;
    if (machine_is_on() && alarm_active(ALARM_FLOWMETER) && brew_active_key())
        light(LED(brew_active_key()), on_phase);
    if (alarm_active(ALARM_FILL_TIMEOUT | ALARM_CORRUPT_DATA))
        light(LEDS_ALL, on_phase);
}

void leds_update(void)
{
    dark = LEDS_ALL;
    if (machine_started()) {
        show_drinks();
        if (menu_is_teaching()) show_teach_mode();
        show_alarms();
        if (question_key()) light(LED(question_key()), blink_fast < 3);
        if (drain_active()) light(LEDS_ALL, blink_fast < 3);
    }
    leds_set(dark);
}
