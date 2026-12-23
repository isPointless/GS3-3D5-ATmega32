/* sensors.h - the four analog inputs: two level probes, two temperatures. */
#ifndef SENSORS_H
#define SENSORS_H
#include <stdint.h>
#include <stdbool.h>

void sensors_init(void);
void sensors_poll(void);                /* reads one input every 6 ms       */
void sensors_tick(void);                /* every 0.1 s                      */

bool boiler_probe_wet(void);
bool tank_probe_wet(void);
uint16_t temperature(uint8_t boiler);   /* COFFEE or STEAM, 0.1 degree      */

/* Temperature probes: readings outside this window mean a broken probe.    */
#define PROBE_READING_MIN 33
#define PROBE_READING_MAX 873

/* For the probe test */
uint16_t temperature_raw(uint8_t boiler);  /* reading 0-885                 */
uint16_t boiler_level_raw(void);           /* reading 0-1023 = 0-5 V        */
uint16_t tank_level_raw(void);

void sensors_check_probes(void);        /* raises or clears probe alarms    */
void sensors_restart_coffee_probe_check(void);
#endif
