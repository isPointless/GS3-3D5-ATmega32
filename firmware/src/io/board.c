/* board.c - pin directions and safe start levels. */
#include "io/board.h"

void board_refresh_directions(void)
{
    DDRA = DDRA_VALUE;
    DDRB = 0xFF;
    DDRC = 0xFF;
    DDRD = DDRD_VALUE;
}

void board_init(void)
{
    PORTA = 0;
    PORTB = 0;
    PORTC = 0;
    PORTD = 0;
    board_refresh_directions();
    ACSR = _BV(ACD);                    /* analog comparator off */
    PORTD |= _BV(KEY_BUFFER);           /* keys off the display bus */
}
