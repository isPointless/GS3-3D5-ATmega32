/* tea.h - hot water from the steam boiler, on a timer. */
#ifndef TEA_H
#define TEA_H
#include <stdbool.h>

void tea_set_idle(bool machine_on);
bool tea_running(void);
void tea_start(void);
void tea_stop(void);
void tea_tick(void);
void tea_update(void);
bool drinks_idle(void);                 /* neither coffee nor tea running */
#endif
