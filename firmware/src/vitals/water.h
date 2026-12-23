/* water.h - reservoir check and automatic filling of the steam boiler. */
#ifndef WATER_H
#define WATER_H
#include <stdint.h>
#include <stdbool.h>

void water_start(void);                 /* call at every power on           */
void water_forget_filled(void);         /* boiler must prove its level again */
void water_tick(void);
void water_second(void);
void water_update(void);

bool water_boiler_filled(void);         /* level reached since power on     */
bool water_supply_ok(void);             /* drinks may start                 */
bool water_steam_heating_allowed(void); /* not while filling for over 30 s  */
void water_delay_fill_after_shot(void);
void pump_release(void);                /* pump off unless still needed     */
#endif
