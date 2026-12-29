/* notice.c - see notice.h. */
#include <string.h>
#include "config.h"
#include "app/notice.h"
#include "app/machine.h"
#include "app/menu.h"
#include "core/drain.h"
#include "display/lcd.h"
#include "io/timing.h"
#include "rs232/link.h"

#define TEXT_TURNS_MAX_S  600           /* taking turns: 10 minutes */
#define TEXT_WHOLE_MAX_S  30            /* whole display: it hides the temperatures */
#define TEXT_WAIT_S       60            /* removed with a key: the user has seen enough */

static uint8_t  notice, notice_timer;
static uint8_t  asked, ask_timer;
static uint8_t  text_how;
static uint16_t text_timer, text_wait;
static char     text[32];

void notice_show(notice_t n)
{
    notice = n;
    notice_timer = n == NOTICE_STOPPED_VOLUME ? SECONDS(3) : SECONDS(2);
}
notice_t notice_shown(void) { return notice; }
void     notice_clear(void) { notice = NOTICE_NONE; }

void question_ask(uint8_t key)
{
    asked = key;
    ask_timer = SECONDS(NO_SCALE_QUESTION_S);
    link_event(EVENT_QUESTION_SHOWN, key, 0, 0);
}
uint8_t question_key(void) { return asked; }

void question_end(bool continued)
{
    if (!asked) return;
    link_event(EVENT_QUESTION_GONE, asked, continued, 0);
    asked = 0;
}

void text_remove(uint8_t reason)
{
    if (!text_how) return;
    text_how = TEXT_NONE;
    if (reason == TEXT_GONE_KEY) text_wait = SECONDS(TEXT_WAIT_S);
    link_event(EVENT_TEXT_GONE, reason, 0, 0);
}

uint8_t text_set(uint8_t how, uint16_t seconds, const uint8_t *chars, uint8_t length)
{
    if (how == TEXT_NONE) { text_remove(TEXT_GONE_MODULE); return TEXT_SHOWN; }
    if (text_wait) return TEXT_REFUSED;
    bool changed = false;
    if (how > TEXT_WHOLE) { how = TEXT_TURNS; changed = true; }
    uint16_t most = how == TEXT_WHOLE ? TEXT_WHOLE_MAX_S : TEXT_TURNS_MAX_S;
    if (seconds < 1)    { seconds = 1;    changed = true; }
    if (seconds > most) { seconds = most; changed = true; }
    if (length > sizeof text) { length = sizeof text; changed = true; }
    memset(text, ' ', sizeof text);
    for (uint8_t i = 0; i < length; i++) {
        uint8_t c = chars[i];
        bool shown = (c >= 32 && c <= 126) || c == (uint8_t)LCD_DEGREE;
        if (!shown) changed = true;
        text[i] = shown ? (char)c : ' ';
    }
    text_remove(TEXT_GONE_REPLACED);
    text_how   = how;
    text_timer = SECONDS(seconds);
    return changed ? TEXT_FITTED : TEXT_SHOWN;
}

uint8_t text_visible(void)
{
    if (!text_how || notice || asked) return TEXT_NONE;
    if (!machine_started() || menu_active() || drain_active()) return TEXT_NONE;
    return text_how;
}
const char *text_chars(void) { return text; }

void notice_tick(void)
{
    if (notice_timer && --notice_timer == 0) notice = NOTICE_NONE;
    if (ask_timer && --ask_timer == 0) question_end(false);
    if (!machine_is_on()) question_end(false);
    if (text_timer && --text_timer == 0) text_remove(TEXT_GONE_TIME);
    COUNT_DOWN(text_wait);
}
