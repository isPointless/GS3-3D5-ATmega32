/* lcd.h - 2 x 16 character display (HD44780 type). */
#ifndef LCD_H
#define LCD_H
#include <stdint.h>
#define LCD_COLUMNS 16
extern char lcd_text[2][LCD_COLUMNS];   /* write here, it appears by itself */
void lcd_init(void);
void lcd_poll(void);                    /* sends at most one character */
#endif
