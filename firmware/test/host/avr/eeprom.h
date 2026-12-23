#pragma once
#include <stdint.h>
#include <string.h>
extern uint8_t *ee;
extern int ee_writes_left;              /* -1 = no limit; 0 = the power is cut, nothing is written any more */
#define A(p) ((uintptr_t)(p)&1023)
static inline void ee_put(uintptr_t a, uint8_t v)
{
    if (ee[a] == v || ee_writes_left == 0) return;
    if (ee_writes_left > 0) ee_writes_left--;
    ee[a] = v;
}
static inline void ee_block(const void *s, uintptr_t a, int n) { for (int i = 0; i < n; i++) ee_put(a + i, ((const uint8_t *)s)[i]); }
#define eeprom_update_block(s,d,n) ee_block(s,A(d),n)
#define eeprom_read_block(d,s,n) memcpy(d,ee+A(s),n)
#define eeprom_read_byte(p) ee[A(p)]
#define eeprom_update_byte(p,v) ee_put(A(p),v)
#define eeprom_read_word(p) (uint16_t)(ee[A(p)]|ee[A(p)+1]<<8)
#define eeprom_update_word(p,v) (ee_put(A(p),(v)&255),ee_put(A(p)+1,(v)>>8))
