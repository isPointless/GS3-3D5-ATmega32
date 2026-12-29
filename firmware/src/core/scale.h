/* scale.h - a Bluetooth scale, through the IoT module (docs/link-protocol.md).
 *
 * The module reports every 0.1 s whether its scale is live, and its reading.
 * The machine works with the difference from the start of each shot, so the
 * scale needs no tare. A jump of more than WEIGHT_BUMP between two readings
 * is not coffee (a cup put down, lifted or knocked): the starting point moves
 * along, and the weight in the cup stays the same.                         */
#ifndef SCALE_H
#define SCALE_H
#include <stdint.h>
#include <stdbool.h>

void    scale_receive(uint8_t flags, int16_t reading);  /* bit 0 = live; 0.1 g */
bool    scale_live(void);           /* switched on (FN + 4), live, fresh */
void    scale_shot_start(void);     /* weigh from here */
int16_t scale_in_cup(void);         /* since the start of the shot, 0.1 g */
void    scale_toggle(void);         /* FN + 4 */
#endif
