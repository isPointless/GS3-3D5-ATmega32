/* timing.c - timer 0 interrupt: the only interrupt in the firmware.
 * Every 1 ms:  count time, sample the flowmeter.
 * Every 3 ms:  send relay and LED data to the shift registers.             */
#include <avr/interrupt.h>
#include <util/atomic.h>
#include "config.h"
#include "io/board.h"
#include "io/timing.h"
#include "io/flow.h"
#include "io/outputs.h"

#define TIMER_RELOAD (256 - 173)                  /* 173 counts = 1.001 ms */

static volatile uint16_t ms_total;
static volatile uint16_t ms_pending;
uint8_t blink_fast, blink_slow;

void timing_init(void)
{
    TCNT0 = TIMER_RELOAD;
    TCCR0 = _BV(CS01) | _BV(CS00);                /* clock / 64 */
    TIMSK = _BV(TOIE0);
}

ISR(TIMER0_OVF_vect)
{
    TCNT0 = TIMER_RELOAD;
    static uint8_t output_slot;
    ms_total++;
    ms_pending++;
    flow_sample((PIND & _BV(FLOWMETER)) != 0);
    if (++output_slot >= 3) {
        output_slot = 0;
        outputs_send();
    }
}

/* The timer is the only interrupt this program uses. If electrical noise turns
 * on another one, it is switched off here and the program simply continues.
 * Without this the chip would restart over and over with the relays as they
 * were.                                                                    */
#ifdef __AVR__
ISR(BADISR_vect)
{
    GICR   = 0;
    TIMSK  = _BV(TOIE0);
    UCSRB  = _BV(RXEN) | _BV(TXEN) | (LINK_PROTOCOL ? _BV(RXCIE) : 0);   /* sending restarts by itself */
    ADCSRA &= ~_BV(ADIE);
    EECR   &= ~_BV(EERIE);
    ACSR   = _BV(ACD);
    SPCR   = 0;
    TWCR   = 0;
    SPMCR  = 0;
}
#endif

uint16_t millis(void)
{
    uint16_t t;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { t = ms_total; }
    return t;
}

bool timing_tick_due(void)
{
    bool due = false;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (ms_pending >= 100) { ms_pending -= 100; due = true; }
    }
    return due;
}

bool timing_second_due(void)
{
    static uint8_t ticks = 9;
    if (ticks) { ticks--; return false; }
    ticks = 9;
    return true;
}

void timing_blink_tick(void)
{
    blink_fast = blink_fast ? blink_fast - 1 : 5;
    blink_slow = blink_slow ? blink_slow - 1 : 10;
}
