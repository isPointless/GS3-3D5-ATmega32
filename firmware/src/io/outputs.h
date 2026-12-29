/* outputs.h - pump, valves, heaters and key LEDs.
 *
 * Two shift registers hold 16 outputs:
 *   STPIC6C595: relays  (bits below)
 *   74HC595D:   bits 0-6 key LEDs (0 = lit), bit 7 coffee heater (1 = on)
 *
 * The control code only changes a working copy. outputs_commit() publishes
 * it as one consistent set at the end of every loop; the interrupt sends it. */
#ifndef OUTPUTS_H
#define OUTPUTS_H
#include <stdint.h>
#include <stdbool.h>

enum {
    RELAY_PUMP         = 0x04,
    RELAY_BREW_VALVE   = 0x08,    /* bits 0 and 1: groups 3 and 2, not used */
    RELAY_STEAM_HEATER = 0x10,
    RELAY_MACHINE_ON   = 0x20,    /* on whenever the machine is on          */
    RELAY_TEA_VALVE    = 0x40,
    RELAY_FILL_VALVE   = 0x80
};
#define LEDS_ALL 0x7F
#define LED(key) (1 << ((key) - 1))

void outputs_init(void);
void outputs_commit(void);
void outputs_send(void);                  /* interrupt only */

void relay_on(uint8_t mask);
void relay_off(uint8_t mask);
bool relay_is_on(uint8_t mask);
void outputs_stop_all_but_machine_on(void);

void coffee_heater_set(bool on);
bool coffee_heater_is_on(void);

void leds_set(uint8_t dark_mask);         /* 1 = dark, as on the wires */
uint8_t outputs_sent_relays(void);        /* as in the shift registers, for debugging */
uint8_t outputs_sent_leds(void);
#endif
