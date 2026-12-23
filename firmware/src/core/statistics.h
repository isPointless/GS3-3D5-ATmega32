/* statistics.h - shot counters, water total, filter and service reminders. */
#ifndef STATISTICS_H
#define STATISTICS_H
#include <stdint.h>
void statistics_load(void);
void statistics_count_shot(uint8_t key);
void statistics_count_tea(void);
void statistics_update(void);           /* call while the machine is ready */
void statistics_check_filter(void);     /* at power on */
void statistics_reset_service(void);    /* keys 1+2 at power-up */
void statistics_reset_filter(void);     /* keys 3+4 at power-up */
#endif
