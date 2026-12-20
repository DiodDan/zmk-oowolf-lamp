/* Host preview of the OLED guide. Prints frames as PBM text to stdout. */
#include "hint_render.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static const struct oowolf_action actions[] = {
    {10, 2, 0, true, "P", 0}, {8, 1, 0, true, "I", 0}, {20, 3, 0, true, "K", 0},
    {7, 1, 1, true, "U", 0},  {31, 3, 1, true, "M", 0}, {19, 4, 0, true, "J", 0},
    {21, 5, 0, true, "L", 0}, {9, 6, 1, true, "O", 0},  {6, 7, 1, true, "Y", 0},
};
static uint8_t fb[128 * 128];
static void frame(const char *name, int w, int h, struct oowolf_view v, int count) {
    oowolf_render(fb, w, h, &v, actions, count);
    printf("P1 %s %d %d\n", name, w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) putchar(fb[y * w + x] ? '1' : '0');
        putchar('\n');
    }
}
int main(void) {
    int n = sizeof(actions) / sizeof(actions[0]);
    struct oowolf_view idle = {true, -1, false, false, 0, 0};
    int sizes[][2] = {{128, 32}, {128, 64}, {32, 128}};
    const char *tag[] = {"128x32", "128x64", "32x128"};
    for (int s = 0; s < 3; s++) {
        char name[64];
        int w = sizes[s][0], h = sizes[s][1];
        snprintf(name, 64, "%s-guide", tag[s]); frame(name, w, h, idle, n);
        snprintf(name, 64, "%s-guide-no-service", tag[s]); frame(name, w, h, idle, n - 2);
        snprintf(name, 64, "%s-hold-I", tag[s]);
        frame(name, w, h, (struct oowolf_view){true, 1, true, true, 600, 0}, n);
        snprintf(name, 64, "%s-hold-M", tag[s]);
        frame(name, w, h, (struct oowolf_view){true, 4, true, true, 600, 0}, n);
        snprintf(name, 64, "%s-hold-J", tag[s]);
        frame(name, w, h, (struct oowolf_view){true, 5, true, true, 600, 0}, n);
        snprintf(name, 64, "%s-pair-progress", tag[s]);
        frame(name, w, h, (struct oowolf_view){true, 7, true, true, 1500, 0}, n);
        snprintf(name, 64, "%s-pair-sending", tag[s]);
        frame(name, w, h, (struct oowolf_view){true, 7, true, true, 5000, 0}, n);
        snprintf(name, 64, "%s-pair-sent", tag[s]);
        frame(name, w, h, (struct oowolf_view){false, 7, false, true, 9000, 500}, n);
        snprintf(name, 64, "%s-unpair-progress", tag[s]);
        frame(name, w, h, (struct oowolf_view){true, 8, true, true, 4000, 0}, n);
        snprintf(name, 64, "%s-unpair-cancelled", tag[s]);
        frame(name, w, h, (struct oowolf_view){false, 8, false, true, 4000, 300}, n);
    }
    return 0;
}
