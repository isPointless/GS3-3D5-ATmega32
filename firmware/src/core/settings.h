/* settings.h - everything kept in EEPROM, at the same addresses as firmware
 * 1.16, so settings survive switching between the two. A second copy, which 1.16 does
 * not know, repairs damage (KEEP_SETTINGS_COPY).                            */
#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { COFFEE = 0, STEAM = 1 };          /* boiler index */
enum { PROBE_LOW = 0, PROBE_MID = 1, PROBE_HIGH = 2 };
#define DOSE_KEYS 5
#define DOSE_CONTINUOUS 1000             /* flowmeter pulses */
#define TIME_DISABLED 100                /* clock on/off time not used */

/* Temperatures are in 0.1 degree, times in 0.1 s unless noted. */
typedef struct __attribute__((packed)) {
    uint8_t  probe_sensitivity;
    uint8_t  fill_stop_delay_s;          /* seconds wet before filling stops */
    uint8_t  fill_start_delay_s;         /* seconds dry before filling starts */
    uint8_t  language;
    char     name[17];
    char     phone[17];
    uint8_t  tea_with_pump;
    uint8_t  prebrew;
    uint8_t  prebrew_off[4];             /* per dose key */
    uint8_t  prebrew_on[4];
    uint8_t  service_shots_x100;          /* 0 = no service reminder */
    uint8_t  fahrenheit;
    uint16_t setpoint[2];                /* COFFEE, STEAM */
    uint16_t kp[2];                      /* x10  */
    uint16_t ki[2];                      /* x100 */
    uint16_t kd[2];                      /* x10  */
    uint16_t pid_band;                   /* PID active within this distance */
    uint16_t filter_litres;             /* 0 = no filter reminder */
    uint8_t  one_heater_at_a_time;       /* 1 = "HALF", 0 = "FULL" */
    uint8_t  clock_format;
    uint8_t  show_shot_timer;            /* "Crono" */
    uint16_t coffee_display_offset;      /* 100 = 0.0; only changes display */
    uint16_t offset_reserved;
    uint8_t  tank_present;
    uint8_t  reserved[9];
    uint32_t shots_since_service;
} settings_t;

typedef struct __attribute__((packed)) {
    uint16_t dose[DOSE_KEYS];            /* pulses per key 1-5 */
    uint8_t  tea_seconds;
} doses_t;

typedef struct __attribute__((packed)) {
    uint8_t on_hour, on_minute, off_hour, off_minute;
    uint8_t closed_day;                  /* 1-7, 0 = none */
} schedule_t;

typedef struct __attribute__((packed)) {
    uint16_t per_key[5];
    uint16_t tea;
    uint32_t total_a;                    /* same count, separate totals */
    uint32_t total_b;
    } counters_t;

/* Brew by weight (not in 1.16, which leaves this EEPROM area alone). */
typedef struct __attribute__((packed)) {
    uint16_t weight[4];                  /* keys 1-4: 0.1 g in the cup when the valve
                                          * closes; 0 = the key stops at its volume */
    uint8_t  scale_on;                   /* FN + 4 */
    uint8_t  backup_percent;             /* a weight shot stops anyway at this % of the volume */
    uint16_t taught[DOSE_KEYS];          /* volume last taught on the machine: the IoT
                                          * module may set at most 1.5 times this    */
} weights_t;

typedef struct { uint16_t coffee_max, coffee_min, steam_max, steam_min, band_max, band_min, offset_max; } limits_t;

extern settings_t settings;
extern doses_t    doses;
extern schedule_t schedule;
extern counters_t counters;
extern weights_t  weights;

void settings_load(void);                /* read and check everything */
void settings_load_sensitivity(void);    /* only this one; writes nothing */
void settings_factory_reset(void);       /* keys 1+3+5 at power-up    */
void settings_save_field(const void *field, uint8_t size);  /* any part of the above */

const limits_t *settings_limits(void);   /* depends on C or F */
uint16_t to_display_unit(uint16_t celsius_x10);
void settings_change_unit(bool fahrenheit);     /* converts and saves everything */

uint8_t  stored_state_read(void);
void     stored_state_write(uint8_t state);
uint16_t stored_litres_read(void);
void     stored_litres_write(uint16_t litres);
bool     stored_probe_lock_read(void);   /* boiler drain, not used by 1.16 */
void     stored_probe_lock_write(bool locked);
#endif
