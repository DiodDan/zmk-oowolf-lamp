/* Gesture tests: entering and leaving lamp mode, and the key stream the
 * central half receives. No key may get stuck and no lamp key may type. */
#include "gesture.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define KEYS 6 /* 0 trigger, 1..3 lamp actions, 4..5 ordinary keys */
static struct oowolf_gesture g;
static int64_t now;
static bool down[KEYS], host_down[KEYS];
static int typed_in_mode, presses, releases;

static int index_of(int key) { return key == 0 ? -2 : key <= 3 ? key - 1 : -1; }

static void ev(int key, bool pressed) {
    struct oowolf_gesture_out o;
    assert(down[key] != pressed);
    down[key] = pressed;
    bool was_mode = g.mode;
    bool consumed = oowolf_gesture_key(&g, index_of(key), pressed, now, true, &o);
    if (o.press >= 0) presses++;
    if (o.release >= 0) releases++;
    if (key == 0) assert(!consumed);
    if (!consumed) {
        /* host must see a well formed stream */
        assert(host_down[key] != pressed);
        host_down[key] = pressed;
        if (pressed && was_mode && key >= 1 && key <= 3) typed_in_mode++;
    }
}

static void tap(int key, int ms) { ev(key, true); now += ms; ev(key, false); }

static bool enter(void) {
    tap(0, 120);
    now += 150;
    ev(0, true);
    return g.mode;
}

int main(void) {
    g.tap_ms = 230;
    g.double_ms = 330;
    now = 1000;
    /* 20 entries and exits with different orders of release */
    for (int i = 0; i < 20; i++) {
        assert(enter());
        ev(1 + i % 3, true);
        now += 50 + i * 30;
        if (i % 2) { ev(0, false); now += 40; ev(1 + i % 3, false); }  /* trigger first */
        else { ev(1 + i % 3, false); now += 40; ev(0, false); }        /* key first */
        assert(!g.mode);
        now += 1000;
    }
    assert(presses == 20 && releases == 20 && typed_in_mode == 0);
    /* slow first tap does not enter */
    tap(0, 300); now += 100; ev(0, true); assert(!g.mode); ev(0, false); now += 1000;
    /* too long a gap does not enter */
    tap(0, 100); now += 400; ev(0, true); assert(!g.mode); ev(0, false); now += 1000;
    /* another key between the taps cancels */
    tap(0, 100); now += 50; tap(4, 30); now += 50; ev(0, true); assert(!g.mode); ev(0, false);
    now += 1000;
    /* a lamp key held before the mode keeps its normal release */
    ev(2, true); now += 400; assert(enter()); ev(2, false); assert(host_down[2] == false);
    ev(0, false); now += 1000;
    /* release of a key pressed in the mode is consumed after leaving it */
    assert(enter()); ev(3, true); ev(0, false); now += 200; ev(3, false);
    assert(!host_down[3]);
    /* ordinary keys pass inside the mode */
    now += 1000; assert(enter()); tap(5, 30); ev(0, false);
    /* reset (sleep) leaves the mode */
    now += 1000; assert(enter());
    struct oowolf_gesture_out o; oowolf_gesture_reset(&g, &o); assert(o.exit && !g.mode);
    ev(0, false);
    /* random fuzz: the host never sees a lamp key pressed in the mode, never sticks */
    srand(7);
    for (int i = 0; i < 200000; i++) {
        int k = rand() % KEYS;
        now += rand() % 400;
        ev(k, !down[k]);
    }
    for (int k = 0; k < KEYS; k++) if (down[k]) ev(k, false);
    for (int k = 0; k < KEYS; k++) assert(!host_down[k]);
    assert(typed_in_mode == 0 && presses == releases);
    printf("gesture OK (%d lamp presses)\n", presses);
    return 0;
}
