/* test_gs3link.c - the protocol library on this computer:
 *     cc -I../../lib/gs3link/src test_gs3link.c ../../lib/gs3link/src/gs3link.c -o t && ./t
 * The reference frames were computed separately (Python) from the protocol text. */
#include <stdio.h>
#include <string.h>
#include "gs3link.h"

static int failed, checks;
#define CHECK(x) do { checks++; if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

static int same(const uint8_t *a, size_t n, const char *hex)
{
    uint8_t b[64]; size_t m = 0; unsigned v;
    for (const char *p = hex; sscanf(p, "%2x", &v) == 1; p += 3) b[m++] = v;
    return n == m && memcmp(a, b, n) == 0;
}

/* Feeds bytes, returns how many valid frames came out; the last one in *f. */
static int feed(gs3_parser *p, const uint8_t *d, size_t n, gs3_frame *f)
{
    int frames = 0;
    for (size_t i = 0; i < n; i++) if (gs3_parser_feed(p, d[i], f)) frames++;
    return frames;
}

int main(void)
{
    uint8_t out[GS3_MAX_FRAME];
    gs3_parser p; gs3_frame f;

    /* checksum */
    CHECK(gs3_crc((const uint8_t *)"123456789", 9) == 0x6F91);

    /* encoders against the reference */
    CHECK(same(out, gs3_encode_module(out, 7, true, false, 3600), "a5 03 81 07 01 10 0e 0e f4"));
    CHECK(same(out, gs3_encode_set(out, 9, GS3_ID_WEIGHT_1, 360), "a5 03 83 09 21 68 01 0c 89"));
    CHECK(same(out, gs3_encode_clock(out, 1, 7, 30, 2, 45), "a5 04 85 01 07 1e 02 2d 60 0d"));
    CHECK(gs3_encode_clock(out, 1, 7, 30, 2, -1) == 3 + 6);            /* without seconds */
    CHECK(gs3_encode_text(out, 1, GS3_TEXT_WHOLE, 10, "0123456789012345678901234567890123456789") == 3 + 32 + 6);

    /* parser: round trip, split, garbage, bad checksum, bad length, back to back */
    gs3_parser_init(&p);
    size_t n = gs3_encode_set(out, 5, 1, 930);
    CHECK(feed(&p, out, n, &f) == 1 && f.type == GS3_SET && f.seq == 5 && f.length == 3);
    CHECK(f.payload[0] == 1 && (f.payload[1] | f.payload[2] << 8) == 930);
    uint8_t noise[] = { 0x00, 0xFF, 0x13, 0x37 };
    CHECK(feed(&p, noise, sizeof noise, &f) == 0);
    CHECK(feed(&p, out, n, &f) == 1);
    out[5] ^= 1; CHECK(feed(&p, out, n, &f) == 0); CHECK(p.bad == 1); out[5] ^= 1;
    uint8_t too_long[] = { GS3_START, 49 }; CHECK(feed(&p, too_long, 2, &f) == 0); CHECK(p.bad == 2);
    uint8_t two[2 * GS3_MAX_FRAME]; size_t a = gs3_encode_command(two, 1, GS3_CMD_ON);
    size_t b = gs3_encode_get(two + a, 2, GS3_GET_SETTINGS);
    CHECK(feed(&p, two, a + b, &f) == 2 && f.type == GS3_GET);

    /* decoders: a STATUS as the firmware builds it */
    uint8_t s[37] = { 0x34, 0x12, GS3_READY, GS3_FLAG_SCALE_LIVE | GS3_FLAG_CLOCK_RUNS, GS3_PHASE_POURING,
                      GS3_ACT_SCALE_ON, 0x9B, 0x03, 0xF4, 0x04, 0x98, 0x03, 0xB0, 0x04, 40, 0,
                      GS3_OUT_PUMP | GS3_OUT_BREW_VALVE, 0x01, 0x80, 0x00, 12, 100, 0, 1,
                      0x6B, 0x01, 0x68, 0x01, 0, 0, 7, 30, 2, 9, 0, GS3_END_WEIGHT, 0 };
    n = gs3_encode(out, GS3_STATUS, 3, s, sizeof s);
    gs3_status st;
    CHECK(feed(&p, out, n, &f) == 1 && gs3_decode_status(&f, &st));
    CHECK(st.time_ms == 0x1234 && st.state == GS3_READY && st.phase == GS3_PHASE_POURING);
    CHECK(st.coffee == 923 && st.steam == 1268 && st.coffee_set == 920 && st.steam_set == 1200);
    CHECK(st.coffee_pid == 40 && st.outputs == (GS3_OUT_PUMP | GS3_OUT_BREW_VALVE) && st.alarms == 0x0080);
    CHECK(st.shot_seconds == 12 && st.shot_pulses == 100 && st.stop_at == 1 && st.cup == 363 && st.target == 360);
    CHECK(st.hour == 7 && st.minute == 30 && st.weekday == 2 && st.events == 9 && st.last_end == GS3_END_WEIGHT);
    /* a shorter STATUS (older firmware): missing fields are 0 */
    n = gs3_encode(out, GS3_STATUS, 4, s, 20);
    CHECK(feed(&p, out, n, &f) == 1 && gs3_decode_status(&f, &st) && st.alarms == 0x0080 && st.shot_seconds == 0);

    uint8_t v[] = { 1, 0x98, 0x03, 33, 0x68, 0x01 };
    n = gs3_encode(out, GS3_VALUES, 5, v, sizeof v);
    uint8_t ids[16]; uint16_t vals[16];
    CHECK(feed(&p, out, n, &f) == 1 && gs3_decode_values(&f, ids, vals, 16) == 2);
    CHECK(ids[0] == 1 && vals[0] == 920 && ids[1] == 33 && vals[1] == 360);

    uint8_t k[4] = { 9, GS3_SET, GS3_BUSY, GS3_WHY_LIMIT };
    gs3_ack ack;
    n = gs3_encode(out, GS3_ACK, 6, k, 4);
    CHECK(feed(&p, out, n, &f) == 1 && gs3_decode_ack(&f, &ack) && ack.seq == 9 && ack.result == GS3_BUSY && ack.reason == GS3_WHY_LIMIT);

    CHECK(gs3_id_read_only(18) && gs3_id_read_only(25) && gs3_id_read_only(40) && gs3_id_read_only(47));
    CHECK(!gs3_id_read_only(17) && !gs3_id_read_only(26) && !gs3_id_read_only(33) && !gs3_id_read_only(39));

    printf("%d checks, %s\n", checks, failed ? "FAILED" : "all passed");
    return failed;
}
