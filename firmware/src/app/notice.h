/* notice.h - what temporarily takes over the display. Nothing here changes
 * what the machine does; screen.c shows it, buttons.c removes it.
 *
 *   machine notice  "Stopped: volume" (3 s), "Scale connect"/"disconnect" (2 s)
 *                   on the lower line. A key removes it and still does its job.
 *   question        "NO SCALE, CONTINUE?": a scale key without a live scale.
 *                   The same key again starts a volume shot, see buttons.c.
 *   module text     from the IoT module, taking turns with the lower line or
 *                   on the whole display, for a limited time. A key only
 *                   removes it (and stops a running drink, as always).
 * Machine screens come first: alarms get their turn, and menus, drain, the
 * question and the notices hide the module text while its time runs on.   */
#ifndef NOTICE_H
#define NOTICE_H
#include <stdint.h>
#include <stdbool.h>

typedef enum { NOTICE_NONE, NOTICE_STOPPED_VOLUME, NOTICE_SCALE_ON, NOTICE_SCALE_OFF } notice_t;
void     notice_show(notice_t n);
notice_t notice_shown(void);
void     notice_clear(void);
void     notice_tick(void);                     /* every 0.1 s */

void    question_ask(uint8_t key);
uint8_t question_key(void);                     /* 0 = no question */
void    question_end(bool continued);

enum { TEXT_NONE, TEXT_TURNS, TEXT_WHOLE };
enum { TEXT_GONE_TIME = 1, TEXT_GONE_KEY, TEXT_GONE_REPLACED, TEXT_GONE_MODULE };
enum { TEXT_SHOWN, TEXT_FITTED, TEXT_REFUSED };   /* TEXT_FITTED: changed to fit */
/* After a key removed a text, no new one for TEXT_WAIT_S. */
uint8_t     text_set(uint8_t how, uint16_t seconds, const uint8_t *chars, uint8_t length);
void        text_remove(uint8_t reason);
uint8_t     text_visible(void);                 /* TEXT_NONE while hidden */
const char *text_chars(void);                   /* 32 characters */
#endif
