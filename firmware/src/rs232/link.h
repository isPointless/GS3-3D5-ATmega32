/* link.h - RS232 port, 1200 baud 8E1.
 * Only used with REQUIRE_RS232_ECHO 1, as in 1.16: before every drink one byte
 * is sent and the same byte must come back (the jumper on CN8) within 0.2 s. */
#ifndef LINK_H
#define LINK_H
#include <stdint.h>
#include <stdbool.h>
void link_init(void);
bool link_confirm(uint8_t key);
#endif
