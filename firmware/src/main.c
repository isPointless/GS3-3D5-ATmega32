/* main.c - GS3 firmware core for the Gicar 3D5 board (ATmega32, 11.0592 MHz).
 *
 * One endless loop. Nothing in it waits long, so every part is visited many
 * times per second. Order matters and follows firmware 1.16:
 *     time -> inputs -> menus -> power state -> water -> tea -> heat -> coffee
 * The outputs are published as one set at the end of every loop.           */
#include <avr/interrupt.h>
#include <avr/wdt.h>
#include "app/notice.h"
#include "vitals/alarms.h"
#include "io/board.h"
#include "core/brew.h"
#include "core/drain.h"
#include "io/flow.h"
#include "vitals/heating.h"
#include "io/keypad.h"
#include "display/lcd.h"
#include "display/leds.h"
#include "rs232/link.h"
#include "app/buttons.h"
#include "app/machine.h"
#include "app/menu.h"
#include "io/outputs.h"
#include "io/rtc.h"
#include "display/screen.h"
#include "io/sensors.h"
#include "core/statistics.h"
#include "core/tea.h"
#include "core/warmup.h"
#include "io/timing.h"
#include "vitals/water.h"

uint16_t alarms;

/* For the serial link's DEBUG answer. */
uint8_t  reset_cause;
uint16_t loop_longest_ms;

/* Free RAM is filled with a pattern before main() runs; what is still the
 * pattern later has never been used by the stack.                          */
extern uint8_t __heap_start;
void paint_stack(void) __attribute__((naked, used, section(".init3")));
void paint_stack(void)
{
    for (uint8_t *p = &__heap_start; p < (uint8_t *)SP; p++) *p = 0xAA;
}

uint16_t stack_unused(void)
{
    uint16_t n = 0;
    for (const uint8_t *p = &__heap_start; p <= (uint8_t *)RAMEND && *p == 0xAA; p++) n++;
    return n;
}

static void run_timers(void)            /* every 0.1 s */
{
    machine_tick();
    water_tick();
    sensors_tick();
    heating_tick();
    flow_tick();
    brew_tick();
    tea_tick();
    drain_tick();
    menu_tick();
    buttons_tick();
    timing_blink_tick();
    notice_tick();
    if (timing_second_due()) {
        water_second();
        brew_second();
        menu_second();
        warmup_second();
    }
    if (machine_started()) rtc_poll();
}

int main(void)
{
    reset_cause = MCUCSR & 0x0F;        /* power-on, reset pin, brown-out, watchdog */
    MCUCSR = 0;
    wdt_enable(WDTO_2S);
    board_init();
    outputs_init();
    link_init();
    sensors_init();
    timing_init();
    sei();
    lcd_init();

    for (;;) {
        uint16_t loop_start = millis();
        /* The watchdog restarts the chip after 2 s. It is only reset on a timer
         * tick, so a stopped timer interrupt (relays no longer updated) also
         * leads to a restart, with everything off.                          */
        bool tick = timing_tick_due();
        if (tick) { wdt_reset(); run_timers(); }

        machine_startup();
        board_refresh_directions();
        sensors_poll();
        lcd_poll();
        keypad_poll();
        warmup_update();

        drain_update();
        menu_handle_fn();
        menu_update();
        machine_update();
        leds_update();

        if (machine_state() == STATE_READY) statistics_update();
        if (machine_started()) {
            water_update();
            sensors_check_probes();
        }
        tea_update();
        heating_update();
        if (COMBINATION_FIRST) buttons_update();
        else                   brew_handle_keys();
        brew_update();
        link_update();

        outputs_commit();
        if (tick) screen_update();
        uint16_t took = millis() - loop_start;
        if (took > loop_longest_ms) loop_longest_ms = took;
    }
}
