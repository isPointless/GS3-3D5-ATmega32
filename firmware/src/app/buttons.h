/* buttons.h - what a key press is meant to do, outside the menus.
 *
 *   One key       acts when it is released, or after COMBINATION_TIME_MS if it
 *                 is held. Until then FN can still join.
 *   FN + a key    is always the combination, whichever came first and whichever
 *                 is released first. If FN comes later than COMBINATION_TIME_MS
 *                 after the other key, both count as separate presses.
 *   Stopping      a drink happens at once, on the press. Another key pressed
 *                 together with it does nothing.
 *   FN + power    during a drink only stops the drink. In standby: nothing.
 *   FN held       teach mode, or the technician menu in standby.
 *
 * With COMBINATION_FIRST 0 this is not used, and the keys work as in 1.16.   */
#ifndef BUTTONS_H
#define BUTTONS_H
void buttons_tick(void);                /* every 0.1 s */
void buttons_update(void);
#endif
