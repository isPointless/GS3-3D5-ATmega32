/* gs3link.c - see gs3link.h.  SPDX-License-Identifier: MIT */
#include <string.h>
#include "gs3link.h"

uint16_t gs3_crc(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xFFFF;
    while (length--) {
        crc ^= *data++;
        for (int bit = 0; bit < 8; bit++) crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
    }
    return crc;
}

bool gs3_id_read_only(uint8_t id)
{
    return (id >= GS3_ID_COFFEE_KP && id <= GS3_ID_OFFSET) || id >= GS3_ID_UNIT;
}

/* ---- Receiving ------------------------------------------------------------ */

void gs3_parser_init(gs3_parser *p) { memset(p, 0, sizeof *p); }

bool gs3_parser_feed(gs3_parser *p, uint8_t byte, gs3_frame *frame)
{
    if (p->count == 0 && byte != GS3_START) return false;
    if (p->count == 1 && byte > GS3_MAX_PAYLOAD) { p->count = 0; p->bad++; return false; }
    p->buffer[p->count++] = byte;
    if (p->count < 6 || p->count < p->buffer[1] + 6) return false;
    p->count = 0;
    uint8_t end = p->buffer[1] + 4;
    uint16_t crc = gs3_crc(p->buffer + 1, end - 1);
    if ((uint16_t)(p->buffer[end] | p->buffer[end + 1] << 8) != crc) { p->bad++; return false; }
    frame->type    = p->buffer[2];
    frame->seq     = p->buffer[3];
    frame->length  = p->buffer[1];
    frame->payload = p->buffer + 4;
    return true;
}

/* Reads a field if the payload has it, else 0. */
typedef struct { const uint8_t *p; uint8_t n, at; } reader;
static uint8_t  r8(reader *r)  { return r->at < r->n ? r->p[r->at++] : (r->at++, 0); }
static uint16_t r16(reader *r) { uint16_t v = r8(r); return v | (uint16_t)r8(r) << 8; }
static uint32_t r32(reader *r) { uint32_t v = r16(r); return v | (uint32_t)r16(r) << 16; }
static reader   open_frame(const gs3_frame *f) { reader r = { f->payload, f->length, 0 }; return r; }

bool gs3_decode_hello(const gs3_frame *f, gs3_hello *o)
{
    if (f->type != GS3_HELLO || f->length < 5) return false;
    reader r = open_frame(f);
    o->protocol = r8(&r); o->major = r8(&r); o->minor = r8(&r); o->power_key = r8(&r); o->features = r8(&r);
    return true;
}

bool gs3_decode_status(const gs3_frame *f, gs3_status *o)
{
    if (f->type != GS3_STATUS || f->length < 6) return false;
    reader r = open_frame(f);
    o->time_ms = r16(&r);
    o->state = r8(&r); o->flags = r8(&r); o->phase = r8(&r); o->activity = r8(&r);
    o->coffee = r16(&r); o->steam = r16(&r); o->coffee_set = r16(&r); o->steam_set = r16(&r);
    o->coffee_pid = r8(&r); o->steam_pid = r8(&r);
    o->outputs = r8(&r); o->lights = r8(&r);
    o->alarms = r16(&r);
    o->shot_seconds = r8(&r); o->shot_pulses = r16(&r); o->stop_at = r8(&r);
    o->cup = (int16_t)r16(&r); o->target = r16(&r); o->warmup_left = r16(&r);
    o->hour = r8(&r); o->minute = r8(&r); o->weekday = r8(&r);
    o->events = r8(&r); o->errors = r8(&r); o->last_end = r8(&r); o->text = r8(&r);
    return true;
}

bool gs3_decode_event(const gs3_frame *f, gs3_event *o)
{
    if (f->type != GS3_EVENT || f->length < 6) return false;
    reader r = open_frame(f);
    o->time_ms = r16(&r); o->code = r8(&r); o->arg = r8(&r); o->value = r16(&r); o->value2 = r16(&r);
    return true;
}

bool gs3_decode_ack(const gs3_frame *f, gs3_ack *o)
{
    if (f->type != GS3_ACK || f->length < 4) return false;
    reader r = open_frame(f);
    o->seq = r8(&r); o->type = r8(&r); o->result = r8(&r); o->reason = r8(&r);
    return true;
}

bool gs3_decode_counters(const gs3_frame *f, gs3_counters *o)
{
    if (f->type != GS3_COUNTERS || f->length < 20) return false;
    reader r = open_frame(f);
    o->total = r32(&r);
    for (int i = 0; i < 5; i++) o->per_key[i] = r16(&r);
    o->hot_water = r16(&r); o->since_service = r32(&r); o->filter_litres = r16(&r);
    return true;
}

bool gs3_decode_raw(const gs3_frame *f, gs3_raw *o)
{
    if (f->type != GS3_RAW || f->length < 26) return false;
    reader r = open_frame(f);
    o->time_ms = r16(&r); o->boiler_level = r16(&r); o->tank_level = r16(&r);
    o->steam_probe = r16(&r); o->coffee_probe = r16(&r); o->steam_c = r16(&r); o->coffee_c = r16(&r);
    o->pulses = r16(&r); o->keys = r8(&r); o->relays = r8(&r); o->leds = r8(&r);
    for (int i = 0; i < 7; i++) o->clock[i] = r8(&r);
    o->restart = r8(&r); o->stored_state = r8(&r); o->drain_lock = r8(&r);
    o->loop_longest_ms = r16(&r); o->stack_unused = r16(&r);
    return true;
}

int gs3_decode_values(const gs3_frame *f, uint8_t *ids, uint16_t *values, int max)
{
    if (f->type != GS3_VALUES) return 0;
    int n = 0;
    for (int i = 0; i + 2 < f->length && n < max; i += 3, n++) {
        ids[n]    = f->payload[i];
        values[n] = f->payload[i + 1] | (uint16_t)f->payload[i + 2] << 8;
    }
    return n;
}

bool gs3_decode_memory(const gs3_frame *f, uint16_t *address, const uint8_t **bytes, uint8_t *count)
{
    if (f->type != GS3_MEMORY || f->length < 2) return false;
    *address = f->payload[0] | (uint16_t)f->payload[1] << 8;
    *bytes   = f->payload + 2;
    *count   = f->length - 2;
    return true;
}

/* ---- Sending ---------------------------------------------------------------- */

size_t gs3_encode(uint8_t *out, uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t length)
{
    if (length > GS3_MAX_PAYLOAD) length = GS3_MAX_PAYLOAD;
    out[0] = GS3_START;
    out[1] = length;
    out[2] = type;
    out[3] = seq;
    if (length) memcpy(out + 4, payload, length);
    uint16_t crc = gs3_crc(out + 1, length + 3);
    out[4 + length] = crc & 0xFF;
    out[5 + length] = crc >> 8;
    return length + 6;
}

size_t gs3_encode_module(uint8_t *out, uint8_t seq, bool scale_live, bool stable, int16_t weight_x10)
{
    uint8_t p[3] = { (uint8_t)((scale_live ? 1 : 0) | (stable ? 2 : 0)),
                     (uint8_t)(weight_x10 & 0xFF), (uint8_t)((uint16_t)weight_x10 >> 8) };
    return gs3_encode(out, GS3_MODULE, seq, p, 3);
}

size_t gs3_encode_command(uint8_t *out, uint8_t seq, uint8_t command)
{
    return gs3_encode(out, GS3_COMMAND, seq, &command, 1);
}

size_t gs3_encode_set(uint8_t *out, uint8_t seq, uint8_t id, uint16_t value)
{
    uint8_t p[3] = { id, (uint8_t)(value & 0xFF), (uint8_t)(value >> 8) };
    return gs3_encode(out, GS3_SET, seq, p, 3);
}

size_t gs3_encode_get(uint8_t *out, uint8_t seq, uint8_t what)
{
    return gs3_encode(out, GS3_GET, seq, &what, 1);
}

size_t gs3_encode_clock(uint8_t *out, uint8_t seq, uint8_t hour, uint8_t minute, uint8_t weekday, int second)
{
    uint8_t p[4] = { hour, minute, weekday, (uint8_t)second };
    return gs3_encode(out, GS3_CLOCK, seq, p, second < 0 ? 3 : 4);
}

size_t gs3_encode_debug_raw(uint8_t *out, uint8_t seq)
{
    uint8_t p = GS3_DEBUG_RAW;
    return gs3_encode(out, GS3_DEBUG, seq, &p, 1);
}

size_t gs3_encode_debug_memory(uint8_t *out, uint8_t seq, uint16_t address, uint8_t count)
{
    uint8_t p[4] = { GS3_DEBUG_MEMORY, (uint8_t)(address & 0xFF), (uint8_t)(address >> 8), count };
    return gs3_encode(out, GS3_DEBUG, seq, p, 4);
}

size_t gs3_encode_text(uint8_t *out, uint8_t seq, uint8_t how, uint16_t seconds, const char *text)
{
    uint8_t p[3 + 32] = { how, (uint8_t)(seconds & 0xFF), (uint8_t)(seconds >> 8) };
    uint8_t n = 0;
    while (text && text[n] && n < 32) { p[3 + n] = (uint8_t)text[n]; n++; }
    return gs3_encode(out, GS3_TEXT, seq, p, 3 + n);
}
