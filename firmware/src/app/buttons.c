/* buttons.c - see buttons.h. */
#include "config.h"
#include "app/buttons.h"
#include "app/machine.h"
#include "app/menu.h"
#include "app/notice.h"
#include "core/scale.h"
#include "core/brew.h"
#include "core/drain.h"
#include "core/tea.h"
#include "io/keypad.h"
#include "io/timing.h"

#define FN_STUCK SECONDS(10)            /* after this FN is ignored until released */

static uint8_t  waiting;                /* key pressed, not acted on yet. 0 = none */
static uint16_t waiting_since;
static bool     fn_waiting;             /* the same for FN */
static uint8_t  fn_held_time;           /* 0.1 s */
static uint8_t  stop_key;               /* just stopped a drink, still down */
static uint16_t stopped_at;
static uint8_t  confirmed;              /* pressed again during its NO SCALE question */

void buttons_tick(void)
{
    if (key_up(KEY_FN))              fn_held_time = 0;
    else if (fn_held_time < FN_STUCK) fn_held_time++;
}

static bool in_time(uint16_t since) { return (uint16_t)(millis() - since) < COMBINATION_TIME_MS; }

static void forget(void) { waiting = stop_key = confirmed = 0; fn_waiting = false; }

/* A key that has just gone down, too short to be sure yet. */
static bool key_coming(void)
{
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key_unsure(key)) return true;
    return false;
}

static bool other_key_down(void)
{
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key != KEY_FN && !key_up(key)) return true;
    return false;
}

/* ---- What the keys do -------------------------------------------------- */

static void single(uint8_t key)
{
    if (!machine_is_on()) {
        if (key == KEY_POWER) machine_power_on();
        return;
    }
    if (menu_active() && !drinks_idle()) return;        /* teaching: one drink at a time */
    uint8_t again = confirmed;
    confirmed = 0;
    if (key == KEY_TEA)        tea_start();
    else if (brew_running())   return;
    else if (key == again)     { if (scale_live()) brew_request(key); else brew_request_volume(key); }
    else if (!menu_active() && brew_needs_scale(key)) question_ask(key);
    else                       brew_request(key);
}

/* A key during the NO SCALE question: the same key confirms it. */
static void answer_question(uint8_t key)
{
    uint8_t asked = question_key();
    if (!asked) return;
    if (key == asked) confirmed = key;
    question_end(key == asked);
}

static void stop_tea(void) { if (tea_running()) tea_stop(); }

static void combination(uint8_t key)
{
    confirmed = 0;
    if (!machine_is_on() || menu_active()) return;
    if (!drinks_idle()) {
        if (key == KEY_POWER) stop_tea();
        return;
    }
    if (key == KEY_POWER) machine_power_off();
    else if (key == 1)    brew_request_cleaning();
    else                  menu_open_shortcut(key);
}

/* ---- Recognising them -------------------------------------------------- */

static void stopped_by(uint8_t key)
{
    waiting = 0;
    fn_waiting = false;
    stop_key = key;
    stopped_at = millis();
}

static bool check_stop(void)
{
    if (brew_running()) {
        for (uint8_t key = 1; key <= KEY_FN; key++) {
            if (!key_take_press(key)) continue;
            bool with_fn = brew_phase() == BREW_WAIT_RELEASE;   /* FN stopped it, still down */
            if (!with_fn)              brew_stop(key);
            else if (key == KEY_POWER) stop_tea();
            stopped_by(key);
            return true;
        }
    }
    if (tea_running() && key_take_press(KEY_TEA)) {
        tea_stop();
        stopped_by(KEY_TEA);
        return true;
    }
    return false;
}

/* A module text on the display: a key only removes it. */
static bool remove_text(void)
{
    if (!text_visible()) return false;
    bool pressed = false;
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key_take_press(key)) pressed = true;
    if (pressed) { forget(); text_remove(TEXT_GONE_KEY); }
    return pressed;
}

/* Keys pressed together with the one that stopped the drink: ignored. Only
 * FN + power goes on to stop the hot water too. It never switches off here. */
static void drop_keys_after_stop(void)
{
    if (!stop_key) return;
    bool finished = key_up(stop_key) && !key_coming();
    if (finished || !in_time(stopped_at)) { stop_key = 0; return; }
    for (uint8_t key = 1; key <= KEY_COUNT; key++) {
        if (key == stop_key || !key_take_press(key)) continue;
        if ((key == KEY_FN && stop_key == KEY_POWER) || (key == KEY_POWER && stop_key == KEY_FN)) stop_tea();
    }
}

static void check_presses(void)
{
    if (key_take_press(KEY_FN)) {
        answer_question(KEY_FN);
        fn_waiting = !waiting;
        if (waiting) combination(waiting);
        waiting = 0;
    }
    for (uint8_t key = 1; key <= KEY_COUNT; key++) {
        if (key == KEY_FN || !key_take_press(key)) continue;
        answer_question(key);
        bool fn_used = key_held(KEY_FN) && !fn_waiting && fn_held_time < FN_STUCK;
        if (fn_waiting) {
            fn_waiting = false;
            combination(key);
        } else if (!waiting && !fn_used) {              /* else a second key: ignored */
            waiting = key;
            waiting_since = millis();
        }
    }
}

static void check_releases(void)
{
    if (waiting && (key_up(waiting) ? !key_unsure(KEY_FN) : !in_time(waiting_since))) {
        single(waiting);
        waiting = 0;
    }
    if (!fn_waiting) return;
    if (key_up(KEY_FN)) {
        if (key_coming()) return;
        fn_waiting = false;
        if (machine_is_on() && !brew_running()) brew_request(KEY_FN);
    } else if (fn_held_time >= (machine_is_on() ? TEACH_HOLD : TECH_MENU_HOLD)) {
        fn_waiting = false;
        if (drinks_idle() && !other_key_down()) menu_open_after_hold();
    }
}

void buttons_update(void)
{
    bool in_menu = menu_active() && !menu_is_teaching();
    if (!machine_started() || drain_active() || in_menu) { forget(); return; }
    if (check_stop()) text_remove(TEXT_GONE_KEY);
    if (remove_text()) return;
    for (uint8_t key = 1; key <= KEY_COUNT; key++)
        if (key_fresh(key)) notice_clear();             /* the key still does its job */
    drop_keys_after_stop();
    check_presses();
    check_releases();
}
