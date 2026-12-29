/* keypad.h - six keys with debounce.
 * Keys are numbered 1-6 as on the machine: 1-4 doses, 5 = FN/continuous,
 * 6 = tea.                                                                 */
#ifndef KEYPAD_H
#define KEYPAD_H
#include <stdint.h>
#include <stdbool.h>

#define KEY_COUNT 6
#define KEY_FN    5
#define KEY_TEA   6

void keypad_poll(void);              /* call every loop; scans every 18 ms  */
bool key_take_press(uint8_t key);    /* true once per press                 */
bool key_fresh(uint8_t key);         /* pressed and not yet taken           */
bool key_held(uint8_t key);          /* down, debounced                     */
bool key_long(uint8_t key);          /* down for about 0.15 s or more       */
bool key_up(uint8_t key);            /* fully released                      */
bool key_unsure(uint8_t key);        /* just went down, not debounced yet   */
void key_mark_long(uint8_t key);     /* treat as already handled            */
uint8_t keypad_raw(void);            /* last scan, bit 0 = key 1, 1 = down  */
#endif
