/* outputs.c - see outputs.h. */
#include <avr/interrupt.h>
#include <util/atomic.h>
#include "io/board.h"
#include "io/outputs.h"

#define COFFEE_HEATER 0x80

static uint8_t relays;                          /* working copy   */
static uint8_t leds_and_coffee = LEDS_ALL;
static volatile uint8_t sent_relays;            /* published copy */
static volatile uint8_t sent_leds = LEDS_ALL;

void outputs_init(void)
{
    relays = 0;
    leds_and_coffee = LEDS_ALL;
    outputs_commit();
}

void outputs_commit(void)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        sent_relays = relays;
        sent_leds   = leds_and_coffee;
    }
}

static void shift_out(uint8_t value)
{
    for (uint8_t bit = 0x80; bit; bit >>= 1) {
        if (value & bit) PORTC |= _BV(SR_DATA);
        else             PORTC &= ~_BV(SR_DATA);
        PORTC |= _BV(SR_CLOCK);
        __asm__ __volatile__("nop\n nop\n nop");
        PORTC &= ~_BV(SR_CLOCK);
    }
}

void outputs_send(void)
{
    static uint8_t led_group;

    PORTC |= _BV(LEDS_GROUP2) | _BV(LEDS_GROUP3);     /* all LED groups off */
    PORTD |= _BV(LEDS_GROUP1);

    shift_out(sent_relays);         /* ends up in the second chip (STPIC)   */
    shift_out(sent_leds);           /* ends up in the first chip (74HC595D) */
    PORTC |= _BV(SR_LATCH);
    __asm__ __volatile__("nop\n nop\n nop");
    PORTC &= ~_BV(SR_LATCH);

    if      (led_group == 0) PORTD &= ~_BV(LEDS_GROUP1);
    else if (led_group == 1) PORTC &= ~_BV(LEDS_GROUP2);
    else                     PORTC &= ~_BV(LEDS_GROUP3);
    if (++led_group >= 3) led_group = 0;
}

void relay_on(uint8_t mask)    { relays |= mask; }
void relay_off(uint8_t mask)   { relays &= ~mask; }
bool relay_is_on(uint8_t mask) { return (relays & mask) != 0; }
void outputs_stop_all_but_machine_on(void) { relays &= RELAY_MACHINE_ON; }

void coffee_heater_set(bool on)
{
    if (on) leds_and_coffee |= COFFEE_HEATER;
    else    leds_and_coffee &= ~COFFEE_HEATER;
}
bool coffee_heater_is_on(void) { return (leds_and_coffee & COFFEE_HEATER) != 0; }
uint8_t outputs_sent_relays(void) { return sent_relays; }
uint8_t outputs_sent_leds(void)   { return sent_leds; }

void leds_set(uint8_t dark_mask)
{
    leds_and_coffee = (leds_and_coffee & COFFEE_HEATER) | (dark_mask & LEDS_ALL);
}
