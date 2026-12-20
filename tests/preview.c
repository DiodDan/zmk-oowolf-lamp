/* Host preview of the OLED screens: still frames and timelines, as text PBM on stdout. */
#include "hint_render.h"
#include <stdio.h>
static const struct oowolf_action actions[] = {
    {10, 2, "P"}, {8, 1, "I"}, {20, 3, "K"}, {19, 4, "J"},
    {21, 5, "L"}, {9, 6, "O"},  {6, 7, "Y"},
};
static uint8_t fb[128 * 128];
static void frame(const char *name, int w, int h, int rot, struct oowolf_view v) {
    oowolf_render(fb, w, h, rot, &v, actions, 7);
    printf("P1 %s %d %d\n", name, w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) putchar(oowolf_view_visible(&v) && fb[y * w + x] ? '1' : '0');
        putchar('\n');
    }
}
#define LONG 100000u
#define V(mode, cmd, pressed, held, since) \
    ((struct oowolf_view){mode, cmd, pressed, true, held, since, LONG})

/* A timeline: lamp mode from `on` to `off`, key `cmd` from `press` to `release` (ms). */
struct story { const char *name; int on, off; uint8_t cmd; int press, release, until; };
static void play(struct story s) {
    char name[48];
    int n = 0;
    for (int t = 0; t <= s.until; t += 40, n++) {
        struct oowolf_view v = {0};
        v.mode = t >= s.on && t < s.off;
        v.mode_ms = (uint32_t)(t >= s.off ? t - s.off : t - s.on);
        if (t < s.on) { v.mode = false; v.mode_ms = LONG; }
        if (s.cmd && t >= s.press) {
            v.command = s.cmd;
            v.accepted = true;
            v.pressed = t < s.release;
            int until = v.pressed ? t : s.release;
            v.held_ms = (uint32_t)(until - s.press);
            v.since_release_ms = v.pressed ? 0 : (uint32_t)(t - s.release);
        }
        snprintf(name, sizeof name, "seq-%s-%03d", s.name, n);
        frame(name, 32, 128, 0, v);
    }
}

int main(void) {
    frame("guide", 32, 128, 0, (struct oowolf_view){true, 0, false, false, 0, 0, LONG});
    frame("tap-P", 32, 128, 0, V(true, 2, true, 400, 0));
    frame("bright-up", 32, 128, 0, V(true, 1, true, 1300, 0));
    frame("bright-down", 32, 128, 0, V(true, 3, true, 1300, 0));
    frame("front-hold-1s", 32, 128, 0, V(true, 4, true, 1000, 0));
    frame("rear-hold-2s", 32, 128, 0, V(true, 5, true, 2500, 0));
    frame("pair-2s-left", 32, 128, 0, V(true, 6, true, 1300, 0));
    frame("pair-sending", 32, 128, 0, V(true, 6, true, 5600, 0));
    frame("pair-done", 32, 128, 0, V(true, 6, false, 9000, 500));
    frame("unpair-cancel", 32, 128, 0, V(true, 7, false, 4000, 500));
    frame("oled-128x32-rot90", 128, 32, 90, (struct oowolf_view){true, 0, false, false, 0, 0, LONG});
    play((struct story){"brightness", 0, 4200, 1, 600, 3400, 4600});
    play((struct story){"light", 0, 4000, 4, 500, 3200, 4400});
    play((struct story){"pair", 0, 14000, 6, 400, 9200, 14400});
    return 0;
}
