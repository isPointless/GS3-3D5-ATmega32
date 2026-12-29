/* brew.h - coffee: volumetric doses, pre-brewing and the cleaning cycle. */
#ifndef BREW_H
#define BREW_H
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    BREW_DISABLED = 4,      /* machine in standby */
    BREW_IDLE     = 6,
    BREW_PREBREW,           /* short wetting, then a pause */
    BREW_POURING,
    BREW_WAIT_RELEASE,      /* FN key ended the shot and is still down */
    BREW_CLEAN_ON,          /* cleaning: 15 x 5 s on, 5 s off */
    BREW_CLEAN_OFF
} brew_phase_t;

brew_phase_t brew_phase(void);
bool brew_running(void);
void brew_set_idle(bool machine_on);
void brew_tick(void);
void brew_second(void);
void brew_handle_keys(void);            /* only with COMBINATION_FIRST 0 */
void brew_request(uint8_t key);         /* key 1-4, or FN = continuous  */
void brew_request_cleaning(void);
void brew_stop(uint8_t key);
void brew_update(void);

uint8_t brew_active_key(void);          /* key of the current or last shot */
void    brew_forget_key(void);
uint8_t brew_seconds(void);

/* Brew by weight, see core/scale.h and docs/link-protocol.md. A key taught
 * with a scale stops at its weight while the scale is live; its volume is
 * the fallback, and WEIGHT_BACKUP_PERCENT of it the backup.                */
enum { LIMIT_VOLUME, LIMIT_WEIGHT, LIMIT_VOLUME_SCALE_LOST };
enum { END_VOLUME = 1, END_WEIGHT, END_KEY, END_MODULE, END_TIME, END_OFF,
       END_PREBREW, END_BACKUP, END_FILL_TIMEOUT };
uint8_t  brew_limit(void);              /* of the current or last shot */
uint16_t brew_target_weight(void);      /* 0.1 g, 0 = none */
uint16_t brew_pulses(void);             /* flowmeter, current or last shot */
uint8_t  brew_end_reason(void);         /* why the last shot ended, 0 = none yet */
bool     brew_needs_scale(uint8_t key); /* a weight key, scale switched on but not live */
void     brew_request_volume(uint8_t key);  /* start it on its volume anyway */
void     brew_stop_by_module(void);

/* FN key tap timer: a tap starts a continuous shot, a hold opens a menu.   */
extern uint8_t fn_timer;

/* Teach mode results: which keys (1-4, 5 = tea) got a new dose. */
extern bool taught[5];

/* What the display says after teaching a drink. */
typedef enum {
    TEACH_NOTHING,          /* no drink taught yet, or one is running       */
    TEACH_DOSE,             /* stored: doses.dose[brew_active_key() - 1]    */
    TEACH_TIME,             /* hot water, stored: doses.tea_seconds         */
    TEACH_NO_FLOW,          /* no flowmeter pulses: the old dose stays      */
    TEACH_NOT_STORED        /* stopped before the pouring began             */
} teach_result_t;
extern teach_result_t teach_result;
#endif
