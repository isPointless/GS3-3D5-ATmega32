/* keypad.c - the keys share port B with the display, so each scan briefly
 * turns the port round, opens the key buffer and restores everything.
 *
 * Each key has a counter: +1 per scan while down, 0 when it is up. With
 * COMBINATION_FIRST a pressed key must be up for two scans, because drinks
 * then start on the release and a bad contact must not look like one.
 * 4 = just pressed, 5 = press handled, 8 = long press.                     */
#include <util/delay.h>
#include "config.h"
#include "io/board.h"
#include "io/keypad.h"
#include "io/timing.h"

#define SCAN_MS 18
enum { PRESSED = 4, TAKEN = 5, LONG_PRESS = 8 };

static uint8_t count[KEY_COUNT];
static uint8_t up_once;                 /* one bit per key */
static uint8_t raw;                     /* last scan, 1 = down, for debugging */

void keypad_poll(void)
{
    static uint16_t last_scan;
    uint16_t now = millis();
    if ((uint16_t)(now - last_scan) < SCAN_MS) return;
    last_scan = now;

    DDRB = 0x00;
    PORTC |= _BV(KEYS_GROUP2);          /* one bit at a time: the interrupt */
    PORTC |= _BV(KEYS_GROUP3);          /* also uses this port              */
    PORTD &= ~_BV(KEY_BUFFER);
    PORTC &= ~_BV(KEYS_GROUP1);
    _delay_us(5);
    uint8_t pins = PINB;
    PORTC |= _BV(KEYS_GROUP1);
    PORTD |= _BV(KEY_BUFFER);
    DDRB = 0xFF;
    raw = ~pins & ((1 << KEY_COUNT) - 1);

    for (uint8_t i = 0; i < KEY_COUNT; i++) {
        bool down = !(pins & (1 << i));
        if (COMBINATION_FIRST) {
            bool first_time_up = !down && count[i] >= PRESSED && !(up_once & (1 << i));
            if (first_time_up) { up_once |= 1 << i; continue; }
            up_once &= ~(1 << i);
        }
        if (!down)                      count[i] = 0;
        else if (count[i] < LONG_PRESS) count[i]++;
    }
}

bool key_take_press(uint8_t key)
{
    if (count[key - 1] != PRESSED) return false;
    count[key - 1] = TAKEN;
    return true;
}
bool key_fresh(uint8_t key)     { return count[key - 1] == PRESSED; }
bool key_held(uint8_t key)      { return count[key - 1] >= PRESSED; }
bool key_long(uint8_t key)      { return count[key - 1] >= LONG_PRESS; }
bool key_up(uint8_t key)        { return count[key - 1] == 0; }
bool key_unsure(uint8_t key)    { return count[key - 1] > 0 && count[key - 1] < PRESSED; }
void key_mark_long(uint8_t key) { count[key - 1] = LONG_PRESS; }
uint8_t keypad_raw(void)        { return raw; }
