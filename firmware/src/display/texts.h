/* texts.h - every text on the display, in Italian, French and English.
 * The texts themselves are in texts.def.                                   */
#ifndef TEXTS_H
#define TEXTS_H
#include <avr/pgmspace.h>
#include <stdint.h>

enum { LANG_ITALIAN, LANG_FRENCH, LANG_ENGLISH, LANG_COUNT };   /* as in 1.16 */

typedef enum {
#define TEXT(id, italian, french, english) id,
#include "display/texts.def"
#undef TEXT
    T_COUNT
} text_id_t;

PGM_P text_get(uint8_t language, text_id_t id);
#endif
