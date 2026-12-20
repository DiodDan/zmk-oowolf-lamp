/* Host tests of the TL03 library with synthetic identities only. */
#include "tl03.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const tl03_profile profiles[] = {{{0x42, 0x24, 0x01}}, {{0x5a, 0x3c, 0x01}}};

/* FNV-1a over every encodable frame: pins the encoder bit for bit. */
static uint32_t encoder_digest(void) {
    uint32_t h = 2166136261u;
    for (int id = 0; id < 2; id++)
        for (int c = 1; c <= 7; c++)
            for (int k = 0; k < 256; k++) {
                tl03_packet f;
                uint8_t a = c >= 6 ? 1 : (uint8_t)(1 + k * 17);
                assert(tl03_encode(profiles[id], c, a, (uint8_t)k, &f));
                assert(!memcmp(f.bytes, "\x23\xbc\x2a\x08", 4));
                assert(f.bytes[19] == 0xfd);
                for (int j = 0; j < 20; j++) h = (h ^ f.bytes[j]) * 16777619u;
            }
    return h;
}

static void test_reject(void) {
    tl03_packet f;
    assert(!tl03_encode(profiles[0], 0, 1, 1, &f));
    assert(!tl03_encode(profiles[0], 8, 1, 1, &f));
    tl03_state s;
    tl03_init(&s, profiles[0], 0);
    assert(!tl03_press(&s, 0, 0));
    assert(tl03_press(&s, TL03_POWER, 0));
    assert(!tl03_press(&s, TL03_POWER, 100000)); /* closer than 210 ms */
    assert(tl03_press(&s, TL03_POWER, 300000));
    assert(s.a == 2); /* same button within 620 ms */
}

static void test_counter_wrap(void) {
    tl03_state s;
    tl03_init(&s, profiles[0], 254);
    assert(tl03_press(&s, TL03_POWER, 0));
    assert(s.b == 255);
    assert(tl03_press(&s, TL03_POWER, 1000000));
    assert(s.b == 0);
}

static void test_controls(void) {
    for (int c = 1; c <= 7; c++) {
        tl03_state s;
        tl03_packet p, ref;
        tl03_init(&s, profiles[1], 215);
        uint32_t t = UINT32_MAX - 400000; /* crosses the 2^32 us wrap */
        assert(tl03_press(&s, c, t));
        unsigned n = 0;
        for (uint32_t dt = 0; dt < 14000000; dt += 7500) {
            if (tl03_next(&s, t + dt, &p)) {
                n++;
                if (c >= 6) assert(dt >= 300000);
                if (c == TL03_FRONT || c == TL03_REAR) {
                    /* light keys never emit service frames */
                    assert(tl03_encode(profiles[1], c, s.a, s.b, &ref));
                    assert(!memcmp(&p, &ref, sizeof(p)));
                }
            }
        }
        assert(!tl03_active(&s, t + 14000000));
        if (c == TL03_PAIR) assert(n == 522);
        if (c == TL03_UNPAIR) assert(n == 960);
        if (c == TL03_POWER) assert(n == 55);
        if (c == TL03_BRIGHTER || c == TL03_DIMMER) assert(s.group == 39);
        if (c == TL03_FRONT || c == TL03_REAR) assert(s.group == 15);
        /* early release */
        assert(tl03_press(&s, c, 0));
        tl03_release(&s, c, 90000);
        if (c >= 6) assert(!tl03_next(&s, 500000, &p));
        else assert(tl03_next(&s, 100000, &p));
        tl03_cancel(&s);
        assert(!tl03_next(&s, 111000, &p));
    }
}

static void test_long_hold(void) {
    /* Holding past the limit stops by itself; release afterwards is harmless. */
    tl03_state s;
    tl03_packet p;
    tl03_init(&s, profiles[0], 0);
    assert(tl03_press(&s, TL03_BRIGHTER, 0));
    unsigned n = 0;
    for (uint32_t t = 0; t < 20000000; t += 7500) n += tl03_next(&s, t, &p);
    assert(n > 40 && !tl03_active(&s, 20000000));
    tl03_release(&s, TL03_BRIGHTER, 20000000);
    assert(!tl03_next(&s, 20007500, &p));
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) {
        printf("%08x\n", encoder_digest());
        return 0;
    }
    assert(encoder_digest() == ENCODER_DIGEST);
    test_reject();
    test_counter_wrap();
    test_controls();
    test_long_hold();
    puts("tl03 library OK");
    return 0;
}
