/* texts.c - see texts.h. The texts of each language are packed one after the
 * other, each ending in a zero, in the order of texts.def. Finding one steps
 * over those before it: about 1 ms, a few times per screen update.        */
#include "config.h"
#include "display/texts.h"

#define STR2(x) #x
#define STR(x)  STR2(x)
#define POWER   STR(KEY_POWER)

static const char italian[] PROGMEM =
#define TEXT(id, italian, french, english) italian "\0"
#include "display/texts.def"
#undef TEXT
    ;
static const char french[] PROGMEM =
#define TEXT(id, italian, french, english) french "\0"
#include "display/texts.def"
#undef TEXT
    ;
static const char english[] PROGMEM =
#define TEXT(id, italian, french, english) english "\0"
#include "display/texts.def"
#undef TEXT
    ;

PGM_P text_get(uint8_t language, text_id_t id)
{
    PGM_P p = language == LANG_ITALIAN ? italian : language == LANG_FRENCH ? french : english;
    for (uint8_t i = 0; i < id; i++)
        while (pgm_read_byte(p++)) { }
    return p;
}
