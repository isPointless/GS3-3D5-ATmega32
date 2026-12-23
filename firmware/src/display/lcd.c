/* lcd.c - lcd_poll() never waits. If the display is busy or disconnected it
 * returns at once, so the display cannot hold up the machine. (1.16 waits
 * for the display without a limit.)                                        */
#include <util/delay.h>
#include <avr/wdt.h>
#include <string.h>
#include "io/board.h"
#include "display/lcd.h"

char lcd_text[2][LCD_COLUMNS];

static void pulse_enable(void)
{
    _delay_us(1);
    PORTA |= _BV(LCD_ENABLE);
    _delay_us(1);
    PORTA &= ~_BV(LCD_ENABLE);
}

static void send(uint8_t value, bool text)
{
    if (text) PORTA |= _BV(LCD_TEXT); else PORTA &= ~_BV(LCD_TEXT);
    PORTA &= ~_BV(LCD_READ);
    DDRB  = 0xFF;
    PORTB = value;
    pulse_enable();
}

static bool busy(void)
{
    DDRB  = 0x00;
    PORTB = 0x00;
    PORTA &= ~_BV(LCD_TEXT);
    PORTA |= _BV(LCD_READ);
    _delay_us(1);
    PORTA |= _BV(LCD_ENABLE);
    _delay_us(1);
    bool b = (PINB & 0x80) != 0;
    PORTA &= ~_BV(LCD_ENABLE);
    PORTA &= ~_BV(LCD_READ);
    DDRB = 0xFF;
    return b;
}

void lcd_init(void)
{
    memset(lcd_text, ' ', sizeof lcd_text);
    for (uint8_t i = 0; i < 3; i++) { wdt_reset(); _delay_ms(20); send(0x38, false); }
    _delay_ms(1);  send(0x0C, false);
    _delay_ms(1);  send(0x01, false);
    _delay_ms(3);  send(0x06, false);
    _delay_ms(1);
}

/* One frame: 3 set-up commands (repairs the display after interference),
 * then for each line one address command and 16 characters.                */
void lcd_poll(void)
{
    static uint8_t step;
    if (busy()) return;
    if (step < 3) {
        static const uint8_t setup[3] = { 0x38, 0x0C, 0x06 };
        send(setup[step], false);
    } else {
        uint8_t position = step - 3;
        uint8_t line     = position / (LCD_COLUMNS + 1);
        uint8_t column   = position % (LCD_COLUMNS + 1);
        if (column == 0) send(0x80 | (line ? 0x40 : 0), false);
        else             send(lcd_text[line][column - 1], true);
    }
    if (++step >= 3 + 2 * (LCD_COLUMNS + 1)) step = 0;
}
