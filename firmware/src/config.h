/* config.h - build options. Everything a user may want to change is here. */
#ifndef CONFIG_H
#define CONFIG_H

#define FIRMWARE_MAJOR 0
#define FIRMWARE_MINOR 3

/* ---- Keypad layout ----------------------------------------------------
 * Original keypad: power = key 6 (tea key), FN + key 3 = steam temperature
 * New keypad:      power = key 3,           FN + key 6 = steam temperature
 * Build with -DOLD_KEYPAD for the original layout.                        */
#ifdef OLD_KEYPAD
#define KEY_POWER       6
#define KEY_STEAM_MENU  3
#else
#define KEY_POWER       3
#define KEY_STEAM_MENU  6
#endif

/* ---- Keys -------------------------------------------------------------- */

/* FN together with another key is always the combination, in any order. Single
 * keys act on release, see app/buttons.h. 0 = as 1.16: keys act on the press,
 * and FN must be down first.                                               */
#ifndef COMBINATION_FIRST
#define COMBINATION_FIRST 1
#endif
/* FN may come this much later than the other key. A single key that is held
 * this long also acts. In ms.                                              */
#define COMBINATION_TIME_MS 400

/* How long to hold keys, in 0.1 s. 1.16: FN 5 s and 10 s. */
#ifndef TEACH_HOLD
#define TEACH_HOLD     25               /* FN, machine on: teach mode        */
#endif
#ifndef TECH_MENU_HOLD
#define TECH_MENU_HOLD 50               /* FN, standby: technician menu      */
#endif
/* FN + KEY_DRAIN, standby. Longer on the original keypad (FN + 1 there), so that
 * a sloppy press of the power keys never starts it.                        */
#ifndef DRAIN_HOLD
#ifdef OLD_KEYPAD
#define DRAIN_HOLD     50
#else
#define DRAIN_HOLD     25
#endif
#endif

/* ---- Warming up -------------------------------------------------------- */

/* The key lights come on when the coffee boiler is this close to its set
 * temperature, in 0.1 C. 0 = as 1.16: from 5 C below.                      */
#ifndef READY_WITHIN
#define READY_WITHIN   10
#endif
/* Timer on the display after that, see core/warmup.h. 0 = no timer.        */
#ifndef WARMUP_TIMER_S
#define WARMUP_TIMER_S 300
#endif
#define WARMUP_COLD    800              /* 80.0 C: from here no timer        */

/* ---- Deliberate differences from firmware 1.16 (0 = same as original) -- */

/* 1.16 accepts any stored steam temperature, even 6553.5 C from a blank
 * EEPROM. With this on, a value outside the menu limits becomes 120.0 C.   */
#ifndef CHECK_STEAM_SETPOINT
#define CHECK_STEAM_SETPOINT 1
#endif

/* 1.16 has one set of PID gains for both boilers. With this on, each boiler
 * has its own set and the technician menu shows both.                      */
#ifndef SEPARATE_PID_GAINS
#define SEPARATE_PID_GAINS 1
#endif

/* After a power cut 1.16 switches itself on again if it was on. With this on
 * it always starts in standby.                                             */
#ifndef STANDBY_AFTER_POWER_CUT
#define STANDBY_AFTER_POWER_CUT 1
#endif

/* 1.16 remembers an FN tap that comes before the water check is finished, and
 * starts the coffee by itself later. With this on such a tap is ignored.   */
#ifndef IGNORE_EARLY_FN_TAP
#define IGNORE_EARLY_FN_TAP 1
#endif

/* Temperature from the official platinum formula (IEC 60751, PT1000). 0 uses the
 * table of 1.16, which is the same curve rounded to 0.2 C.                  */
#ifndef PT1000_FORMULA
#define PT1000_FORMULA 1
#endif

/* ---- Broken or doubtful hardware ---------------------------------------
 * Rule: a short disturbance never stops the machine, and everything here
 * recovers by itself as soon as the hardware is normal again.              */

/* A temperature probe must read nonsense (open or shorted) for this long,
 * without a break, before its heater stops. 5 s as in 1.16: damp in a
 * connector is ignored, and 5 s of extra heating does no harm.             */
#ifndef PROBE_FAULT_DELAY_S
#define PROBE_FAULT_DELAY_S 5
#endif

/* The automatic on/off times are only used while the clock really runs (the
 * seconds change). A dead clock could otherwise switch the machine on. This
 * never affects coffee, water or heating.                                  */
#ifndef CHECK_CLOCK_RUNS
#define CHECK_CLOCK_RUNS 1
#endif

/* 1.16 checks most stored settings only against a maximum. With this on also
 * against a minimum, and the display settings are checked too.             */
#ifndef CHECK_ALL_SETTINGS
#define CHECK_ALL_SETTINGS 1
#endif

/* Keep a second copy of the settings, doses and on/off times, with a check
 * number. Damage is then repaired with your own values, without an alarm.   */
#ifndef KEEP_SETTINGS_COPY
#define KEEP_SETTINGS_COPY 1
#endif

/* 1.16 makes no drink without the jumper on CN8 (RS232 echo). With 0 the jumper
 * is not needed and nothing is sent. 1 is only useful with a payment system. */
#ifndef REQUIRE_RS232_ECHO
#define REQUIRE_RS232_ECHO 0
#endif

/* ---- Small corrections of 1.16 ---------------------------------------- */

/* Stopping a coffee during pre-brewing: 1.16 lets the pump run on for some
 * seconds against closed valves.                                           */
#ifndef PREBREW_STOP_STOPS_PUMP
#define PREBREW_STOP_STOPS_PUMP 1
#endif

/* Teaching a dose without any flow (flowmeter fault): 1.16 stores a dose of 0
 * and the key does nothing from then on. With this on the old dose stays.   */
#ifndef IGNORE_ZERO_DOSE
#define IGNORE_ZERO_DOSE 1
#endif

/* ---- Temperature calibration -------------------------------------------
 * What the probe test (keys 4 + 6 at power-up) shows with a resistor in place
 * of a probe. To check: connect 1000 and 1500 ohm resistors, compare, and put
 * the real readings here. Until then these come from the table in 1.16.     */
#define COFFEE_READING_1000_OHM  104.5f
#define COFFEE_READING_1500_OHM  775.4f
#define STEAM_READING_1000_OHM   104.5f
#define STEAM_READING_1500_OHM   775.4f
#define PROBE_LOAD_OHM           62000.0f     /* bends the line slightly; from the same table */

/* ---- Steam boiler drain (not in 1.16) ----------------------------------
 * FN + KEY_DRAIN held (DRAIN_HOLD) in standby: the hot water key. The valve waits for
 * all keys to be released first, so no hand is under the spout. On the old
 * keypad key 6 is also power, so key 1 is used there.
 * 0 leaves the function out completely.                                    */
#ifndef BOILER_DRAIN
#define BOILER_DRAIN 1
#endif
#ifdef OLD_KEYPAD
#define KEY_DRAIN       1
#else
#define KEY_DRAIN       6
#endif
#define DRAIN_COUNTDOWN_S 5     /* after releasing the keys */
#define DRAIN_LIMIT_S   180     /* the valve closes after this many seconds */
#define DRAIN_MIN_TEMP  1000    /* 100.0 C: below this there is no pressure */

/* ---- Serial link to an IoT module, and a scale (not in 1.16) -----------
 * Protocol: docs/link-protocol.md. CN8, 9600 baud 8N1. Without a module
 * nothing changes. 0 leaves it out; CN8 is then free for REQUIRE_RS232_ECHO. */
#ifndef LINK_PROTOCOL
#define LINK_PROTOCOL 1
#endif
#if LINK_PROTOCOL && REQUIRE_RS232_ECHO
#error "LINK_PROTOCOL and REQUIRE_RS232_ECHO both use CN8: switch one off"
#endif
#define LINK_BAUD 9600

/* FN + 4 switches the scale on and off. 0 = as 1.16: FN + 4 opens pre-brewing
 * (which is also in the user menu).                                        */
#ifndef FN4_SCALE
#define FN4_SCALE 1
#endif

#define WEIGHT_BACKUP_PERCENT 120   /* a weight shot stops anyway here; default of setting 38 */
#define WEIGHT_BUMP           20    /* 2.0 g between two readings is not coffee: a bump */
#define WEIGHT_TEACH_MIN      50    /* 5.0 g: less in the cup when teaching = no scale */
#define SCALE_TIMEOUT_MS      500   /* no fresh reading for this long = no scale */
#define NO_SCALE_QUESTION_S   10    /* "NO SCALE, CONTINUE?" waits this long */

#endif
