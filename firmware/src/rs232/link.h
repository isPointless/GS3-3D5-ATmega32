/* link.h - CN8, the ATmega's serial port.
 *
 * LINK_PROTOCOL 1: 9600 baud 8N1 to an IoT module, see docs/link-protocol.md.
 *   Receiving and sending run in interrupts with buffers: nothing ever waits
 *   for the module, and a missing module changes nothing. If the machine
 *   hears its own frames (the 1.16 jumper on CN8), it stays quiet and tries
 *   again every 10 s.
 * REQUIRE_RS232_ECHO 1 (instead): as 1.16, 1200 baud 8E1, before every drink
 *   one byte is sent and the same byte must come back within 0.2 s.        */
#ifndef LINK_H
#define LINK_H
#include <stdint.h>
#include <stdbool.h>
#include "config.h"

void link_init(void);
bool link_confirm(uint8_t key);         /* REQUIRE_RS232_ECHO, else always true */

/* EVENT codes */
enum {
    EVENT_KEY = 1, EVENT_SHOT_START, EVENT_SHOT_END, EVENT_SCALE_LOST,
    EVENT_QUESTION_SHOWN, EVENT_QUESTION_GONE, EVENT_TEA_START, EVENT_TEA_END,
    EVENT_ON, EVENT_OFF, EVENT_ALARM_ON, EVENT_ALARM_OFF, EVENT_SETTING,
    EVENT_DRAIN, EVENT_TEXT_GONE
};
/* Setting ids that the machine itself changes (teaching, FN + 4) */
enum { SETTING_DOSE = 12, SETTING_TEA_TIME = 17, SETTING_WEIGHT = 33, SETTING_SCALE_ON = 39 };

#if LINK_PROTOCOL
void link_update(void);                 /* every loop */
void link_event(uint8_t code, uint8_t arg, uint16_t value, uint16_t value2);
void link_setting_changed(uint8_t id, uint16_t value);
void link_item_changed(uint8_t edit_item);      /* a menu stored this item */
#else
static inline void link_update(void) { }
static inline void link_event(uint8_t c, uint8_t a, uint16_t v, uint16_t w) { (void)c; (void)a; (void)v; (void)w; }
static inline void link_setting_changed(uint8_t id, uint16_t v) { (void)id; (void)v; }
static inline void link_item_changed(uint8_t item) { (void)item; }
#endif

/* For the DEBUG answer, kept by main.c */
extern uint8_t  reset_cause;            /* MCUCSR at start-up */
extern uint16_t loop_longest_ms;
uint16_t stack_unused(void);
#endif
