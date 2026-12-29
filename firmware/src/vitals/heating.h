/* heating.h - coffee boiler heater (74HC595D) and steam boiler heater (STPIC). */
#ifndef HEATING_H
#define HEATING_H
#include <stdbool.h>

void heating_tick(void);
void heating_update(void);
void heating_off(void);                 /* both off, used by standby */
bool heating_coffee_ready(void);        /* has been at its set temperature, see READY_WITHIN */
void heating_forget_ready(void);
bool heating_blocked(void);             /* neither heater may run now, for the display */
#endif
