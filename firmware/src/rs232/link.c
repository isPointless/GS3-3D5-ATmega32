/* link.c - see link.h. */
#include <avr/pgmspace.h>
#include "config.h"
#include "io/board.h"
#include "rs232/link.h"
#include "app/menu.h"
#include "io/timing.h"

#define BAUD_1200     575               /* 11.0592 MHz / 16 / 1200 - 1 */
#define ECHO_TIMEOUT  200               /* ms */

static const uint8_t key_code[6] PROGMEM = { 0x11, 0x12, 0x13, 0x14, 0x19, 0x15 };

void link_init(void)
{
    UBRRH = BAUD_1200 >> 8;
    UBRRL = BAUD_1200 & 0xFF;
    UCSRC = _BV(URSEL) | _BV(UPM1) | _BV(UCSZ1) | _BV(UCSZ0);   /* 8E1 */
    UCSRB = _BV(RXEN) | _BV(TXEN);
}

static bool receive(uint8_t *byte)
{
    uint16_t start = millis();
    while (!(UCSRA & _BV(RXC))) {
        if ((uint16_t)(millis() - start) >= ECHO_TIMEOUT) return false;
    }
    bool ok = !(UCSRA & (_BV(FE) | _BV(DOR) | _BV(PE)));
    *byte = UDR;
    return ok;
}

bool link_confirm(uint8_t key)
{
    if (!REQUIRE_RS232_ECHO) return true;

    uint8_t code = pgm_read_byte(&key_code[key - 1]);
    uint8_t reply;

    while (UCSRA & _BV(RXC)) (void)UDR;                 /* drop old bytes */
    while (!(UCSRA & _BV(UDRE))) { }
    UDR = code;
    if (!receive(&reply)) return false;
    if (reply == code) return true;
    /* 1.16 also accepts these replies, presumably from a payment system */
    return menu_is_teaching() ? reply >= 0x0E : (reply >= 0x01 && reply <= 0x0F);
}
