/* lcd.h - 2 x 16 character display (HD44780 type). */
#ifndef LCD_H
#define LCD_H
#include <stdint.h>
#define LCD_COLUMNS 16
/* Characters of the display's own set (HD44780, Japanese ROM), as 1.16 uses them */
#define LCD_DEGREE ((char)0xDF)          /* degree sign                            */
#define LCD_BLOCK  ((char)0xFF)          /* all dots on: heater on                 */
#define LCD_BOX    ((char)0xDB)          /* katakana "ro", an empty box: heater off */
extern char lcd_text[2][LCD_COLUMNS];   /* write here, it appears by itself */
void lcd_init(void);
void lcd_poll(void);                    /* sends at most one character */
#endif
