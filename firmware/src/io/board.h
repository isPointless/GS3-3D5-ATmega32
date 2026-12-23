/* board.h - how the ATmega32 is wired on the Gicar 3D5 board. */
#ifndef BOARD_H
#define BOARD_H
#include <avr/io.h>
#include <stdint.h>
#include <stdbool.h>

/* Port A: 4 analog inputs, clock data, 3 display control lines */
enum { ADC_BOILER_LEVEL = 0, ADC_TANK_LEVEL = 1, ADC_STEAM_TEMP = 2, ADC_COFFEE_TEMP = 3 };
#define RTC_SDA     PA4     /* M41T56 data, open drain                      */
#define LCD_ENABLE  PA5
#define LCD_READ    PA6     /* high = read from display                     */
#define LCD_TEXT    PA7     /* high = text, low = command                   */
#define DDRA_VALUE  (_BV(LCD_ENABLE) | _BV(LCD_READ) | _BV(LCD_TEXT))

/* Port B: display data bus, shared with the keys (bit 0-5 = key 1-6)       */

/* Port C: shift registers, keypad selects, LED selects                     */
#define SR_DATA     PC0
#define SR_CLOCK    PC1
#define SR_LATCH    PC2
#define KEYS_GROUP1 PC3     /* low = this group's keys are on port B        */
#define KEYS_GROUP2 PC4
#define KEYS_GROUP3 PC5
#define LEDS_GROUP2 PC6     /* low = this group's LEDs are lit              */
#define LEDS_GROUP3 PC7

/* Port D: serial link, LED select, key buffer, flowmeter, clock            */
#define LEDS_GROUP1 PD2
#define KEY_BUFFER  PD3     /* low = keys are connected to port B           */
#define FLOWMETER   PD6
#define RTC_SCL     PD7
#define DDRD_VALUE  (_BV(PD1) | _BV(LEDS_GROUP1) | _BV(KEY_BUFFER) | _BV(RTC_SCL))

void board_init(void);
void board_refresh_directions(void);   /* rewritten every loop against noise */

#endif
