#pragma once
#include <string.h>
#include <stdint.h>
#define PROGMEM
#define memcpy_P memcpy
#define pgm_read_word(p) (*(const uint16_t*)(p))
#define pgm_read_byte(p) (*(const uint8_t*)(p))
typedef const char *PGM_P;
#define PSTR(s) (s)
