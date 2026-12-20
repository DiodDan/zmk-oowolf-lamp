/* Host preview of the OLED guide. Prints frames as text PBM to stdout. */
#include "hint_render.h"
#include <stdio.h>
static const struct oowolf_action actions[] = {
    {10, 2, "P"}, {8, 1, "I"}, {20, 3, "K"}, {19, 4, "J"}, {21, 5, "L"},
};
static uint8_t fb[128 * 128];
static void frame(const char *name, int w, int h, int rot, struct oowolf_view v) {
    oowolf_render(fb, w, h, rot, &v, actions, 5);
    printf("P1 %s %d %d\n", name, w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) putchar(fb[y * w + x] ? '1' : '0');
        putchar('\n');
    }
}
int main(void) {
    frame("guide", 32, 128, 0, (struct oowolf_view){true, 0, false, false, 0, 0});
    frame("hold-I", 32, 128, 0, (struct oowolf_view){true, 1, true, true, 600, 0});
    frame("hold-J", 32, 128, 0, (struct oowolf_view){true, 4, true, true, 600, 0});
    frame("pair-progress", 32, 128, 0, (struct oowolf_view){false, 6, true, true, 1500, 0});
    frame("pair-sending", 32, 128, 0, (struct oowolf_view){false, 6, true, true, 5000, 0});
    frame("pair-sent", 32, 128, 0, (struct oowolf_view){false, 6, false, true, 9000, 500});
    frame("unpair-stopped", 32, 128, 0, (struct oowolf_view){false, 7, false, true, 4000, 300});
    frame("oled-128x32-rot90", 128, 32, 90, (struct oowolf_view){true, 0, false, false, 0, 0});
    frame("oled-128x32-rot270", 128, 32, 270, (struct oowolf_view){true, 0, false, false, 0, 0});
    return 0;
}
