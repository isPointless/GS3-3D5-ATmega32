/* gs3link.h - the module side of the serial link to the GS3 3D5 firmware.
 *
 * Plain C, no Arduino or ESP-IDF: frames, checksum, and every message of
 * firmware/docs/link-protocol.md, encoded and decoded. Line: 9600 8N1.
 *
 *   gs3_parser p; gs3_parser_init(&p);
 *   for each received byte:
 *       gs3_frame f;
 *       if (gs3_parser_feed(&p, byte, &f)) {
 *           gs3_status s;
 *           if (f.type == GS3_STATUS && gs3_decode_status(&f, &s)) ...
 *       }
 *   uint8_t out[GS3_MAX_FRAME];
 *   size_t n = gs3_encode_set(out, seq++, GS3_ID_COFFEE_TEMP, 930);   then send n bytes
 *
 * Numbers in the protocol are little-endian. Decoders accept longer payloads
 * (later firmware adds fields at the end) and leave missing fields at 0.
 *
 * SPDX-License-Identifier: MIT                                              */
#ifndef GS3LINK_H
#define GS3LINK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GS3_BAUD         9600
#define GS3_START        0xA5
#define GS3_MAX_PAYLOAD  48
#define GS3_MAX_FRAME    (GS3_MAX_PAYLOAD + 6)
#define GS3_PROTOCOL     1

/* Frame types: from the machine 0x01-0x7F, from the module 0x81-0xFF */
enum {
    GS3_HELLO = 0x01, GS3_STATUS, GS3_EVENT, GS3_ACK, GS3_VALUES, GS3_COUNTERS, GS3_RAW, GS3_MEMORY,
    GS3_MODULE = 0x81, GS3_COMMAND, GS3_SET, GS3_GET, GS3_CLOCK, GS3_DEBUG, GS3_TEXT
};

enum { GS3_CMD_ON = 1, GS3_CMD_OFF, GS3_CMD_STOP, GS3_CMD_RESET_FILTER, GS3_CMD_RESET_SERVICE, GS3_CMD_HELLO };
enum { GS3_GET_SETTINGS = 1, GS3_GET_COUNTERS, GS3_GET_HELLO };
enum { GS3_DEBUG_RAW = 1, GS3_DEBUG_MEMORY };
enum { GS3_TEXT_REMOVE, GS3_TEXT_TURNS, GS3_TEXT_WHOLE };

/* ACK result and reason */
enum { GS3_DONE, GS3_REFUSED, GS3_OUT_OF_RANGE, GS3_UNKNOWN, GS3_WRONG_LENGTH, GS3_BUSY, GS3_CHANGED_TO_FIT };
enum { GS3_WHY_OFF = 1, GS3_WHY_MENU = 3, GS3_WHY_DRINK, GS3_WHY_DRAIN, GS3_WHY_NOT_ALLOWED,
       GS3_WHY_LIMIT, GS3_WHY_DISMISSED };

/* Machine states, brew phases */
enum { GS3_STARTING = 1, GS3_PROBE_TEST, GS3_RESET_DONE, GS3_STANDBY, GS3_FILLING, GS3_READY };
enum { GS3_PHASE_DISABLED = 4, GS3_PHASE_IDLE = 6, GS3_PHASE_PREBREW, GS3_PHASE_POURING,
       GS3_PHASE_FN_RELEASE, GS3_PHASE_CLEAN_ON, GS3_PHASE_CLEAN_OFF };

/* STATUS flags (byte 3), activity (byte 5), outputs (byte 16) */
enum { GS3_FLAG_MODULE = 0x01, GS3_FLAG_SCALE_LIVE = 0x02, GS3_FLAG_FAHRENHEIT = 0x04,
       GS3_FLAG_CLOCK_RUNS = 0x08, GS3_FLAG_BOILER_WET = 0x10, GS3_FLAG_TANK_WET = 0x20,
       GS3_FLAG_HEAT_BLOCKED = 0x40, GS3_FLAG_MENU = 0x80 };
enum { GS3_ACT_HOT_WATER = 0x01, GS3_ACT_WARMUP = 0x02, GS3_ACT_QUESTION = 0x04, GS3_ACT_SCALE_ON = 0x08 };
enum { GS3_OUT_COFFEE_HEATER = 0x01, GS3_OUT_STEAM_HEATER = 0x02, GS3_OUT_PUMP = 0x04,
       GS3_OUT_BREW_VALVE = 0x08, GS3_OUT_TEA_VALVE = 0x10, GS3_OUT_FILL_VALVE = 0x20,
       GS3_OUT_MACHINE_ON = 0x40 };

/* EVENT codes and shot end reasons */
enum {
    GS3_EV_KEY = 1, GS3_EV_SHOT_START, GS3_EV_SHOT_END, GS3_EV_SCALE_LOST, GS3_EV_QUESTION_SHOWN,
    GS3_EV_QUESTION_GONE, GS3_EV_TEA_START, GS3_EV_TEA_END, GS3_EV_ON, GS3_EV_OFF,
    GS3_EV_ALARM_ON, GS3_EV_ALARM_OFF, GS3_EV_SETTING, GS3_EV_DRAIN, GS3_EV_TEXT_GONE
};
enum { GS3_END_VOLUME = 1, GS3_END_WEIGHT, GS3_END_KEY, GS3_END_MODULE, GS3_END_TIME, GS3_END_OFF,
       GS3_END_PREBREW, GS3_END_BACKUP, GS3_END_FILL_TIMEOUT };

/* Setting ids (see the protocol for units and limits) */
enum {
    GS3_ID_COFFEE_TEMP = 1, GS3_ID_STEAM_TEMP, GS3_ID_PREBREW, GS3_ID_PREBREW_ON_1,
    GS3_ID_PREBREW_OFF_1 = 8, GS3_ID_DOSE_1 = 12, GS3_ID_DOSE_FN = 16, GS3_ID_TEA_TIME,
    GS3_ID_COFFEE_KP, GS3_ID_STEAM_KP = 21, GS3_ID_PID_RANGE = 24, GS3_ID_OFFSET, GS3_ID_SHOT_TIMER,
    GS3_ID_ON_HOUR, GS3_ID_ON_MINUTE, GS3_ID_OFF_HOUR, GS3_ID_OFF_MINUTE, GS3_ID_DAY_OFF,
    GS3_ID_CLOCK_12H, GS3_ID_WEIGHT_1, GS3_ID_BACKUP = 38, GS3_ID_SCALE_ON, GS3_ID_UNIT,
    GS3_ID_LAST = 47
};
bool gs3_id_read_only(uint8_t id);      /* the module may not change it */

uint16_t gs3_crc(const uint8_t *data, size_t length);   /* CRC-16/MCRF4XX */

/* ---- Receiving ------------------------------------------------------------ */

typedef struct {
    uint8_t        type, seq, length;
    const uint8_t *payload;             /* points into the parser: use before the next byte */
} gs3_frame;

typedef struct {
    uint8_t  buffer[GS3_MAX_FRAME];
    uint8_t  count;
    uint32_t bad;                       /* frames dropped: length or checksum wrong */
} gs3_parser;

void gs3_parser_init(gs3_parser *p);
bool gs3_parser_feed(gs3_parser *p, uint8_t byte, gs3_frame *frame);   /* true: a valid frame */

typedef struct { uint8_t protocol, major, minor, power_key, features; } gs3_hello;

typedef struct {
    uint16_t time_ms;
    uint8_t  state, flags, phase, activity;
    uint16_t coffee, steam, coffee_set, steam_set;      /* 0.1 degree, unit: GS3_FLAG_FAHRENHEIT */
    uint8_t  coffee_pid, steam_pid;                     /* % */
    uint8_t  outputs, lights;
    uint16_t alarms;
    uint8_t  shot_seconds;
    uint16_t shot_pulses;
    uint8_t  stop_at;                                   /* 0 volume, 1 weight, 2 volume, scale lost */
    int16_t  cup;                                       /* 0.1 g */
    uint16_t target;                                    /* 0.1 g */
    uint16_t warmup_left;
    uint8_t  hour, minute, weekday;                     /* weekday 1 = Monday ... 7 = Sunday */
    uint8_t  events, errors, last_end, text;
} gs3_status;

typedef struct { uint16_t time_ms; uint8_t code, arg; uint16_t value, value2; } gs3_event;
typedef struct { uint8_t seq, type, result, reason; } gs3_ack;

typedef struct {
    uint32_t total;
    uint16_t per_key[5];                /* keys 1-4, FN */
    uint16_t hot_water;
    uint32_t since_service;
    uint16_t filter_litres;
} gs3_counters;

typedef struct {
    uint16_t time_ms, boiler_level, tank_level, steam_probe, coffee_probe, steam_c, coffee_c, pulses;
    uint8_t  keys, relays, leds, clock[7], restart, stored_state, drain_lock;
    uint16_t loop_longest_ms, stack_unused;
} gs3_raw;

bool gs3_decode_hello(const gs3_frame *f, gs3_hello *out);
bool gs3_decode_status(const gs3_frame *f, gs3_status *out);
bool gs3_decode_event(const gs3_frame *f, gs3_event *out);
bool gs3_decode_ack(const gs3_frame *f, gs3_ack *out);
bool gs3_decode_counters(const gs3_frame *f, gs3_counters *out);
bool gs3_decode_raw(const gs3_frame *f, gs3_raw *out);
/* VALUES: up to max pairs into ids/values, returns how many */
int  gs3_decode_values(const gs3_frame *f, uint8_t *ids, uint16_t *values, int max);
/* MEMORY: start address, and the bytes (points into the frame) */
bool gs3_decode_memory(const gs3_frame *f, uint16_t *address, const uint8_t **bytes, uint8_t *count);

/* ---- Sending: each writes one whole frame to out (GS3_MAX_FRAME bytes),
 *      and returns its length.                                              */

size_t gs3_encode(uint8_t *out, uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t length);
size_t gs3_encode_module(uint8_t *out, uint8_t seq, bool scale_live, bool stable, int16_t weight_x10);
size_t gs3_encode_command(uint8_t *out, uint8_t seq, uint8_t command);
size_t gs3_encode_set(uint8_t *out, uint8_t seq, uint8_t id, uint16_t value);
size_t gs3_encode_get(uint8_t *out, uint8_t seq, uint8_t what);
/* weekday 1 = Monday ... 7 = Sunday; second < 0: keep the machine's seconds */
size_t gs3_encode_clock(uint8_t *out, uint8_t seq, uint8_t hour, uint8_t minute, uint8_t weekday, int second);
size_t gs3_encode_debug_raw(uint8_t *out, uint8_t seq);
size_t gs3_encode_debug_memory(uint8_t *out, uint8_t seq, uint16_t address, uint8_t count);
/* how: GS3_TEXT_TURNS / WHOLE / REMOVE; text: up to 32 characters, longer is cut off */
size_t gs3_encode_text(uint8_t *out, uint8_t seq, uint8_t how, uint16_t seconds, const char *text);

#ifdef __cplusplus
}
#endif
#endif
