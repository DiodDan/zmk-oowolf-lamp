/* Pure rendering of the lamp key guide into a 1 byte per pixel buffer.
 * No Zephyr or LVGL dependency, so it also runs on a host for previews. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lamp.h"

struct oowolf_view {
    bool mode;          /* lamp mode held */
    int8_t active;      /* last action index pressed in this mode, -1 none */
    bool pressed;       /* that action key is still down */
    bool accepted;      /* the press started a command */
    uint32_t held_ms;   /* press to release, or to now while pressed */
    uint32_t since_release_ms;
};

/* Service timeline of the v9 sequence, ms from the key press. */
#define OOWOLF_PAIR_SPECIAL_MS 3286
#define OOWOLF_PAIR_END_MS 8300
#define OOWOLF_UNPAIR_SPECIAL_MS 8270
#define OOWOLF_UNPAIR_END_MS 13000
#define OOWOLF_RESULT_MS 4000

/* fb[y * w + x] = 1 for a lit pixel. */
void oowolf_render(uint8_t *fb, int w, int h, const struct oowolf_view *v,
                   const struct oowolf_action *actions, int count);
/* Whether the overlay should be on screen. */
bool oowolf_view_visible(const struct oowolf_view *v, const struct oowolf_action *actions);
/* Milliseconds until the picture changes by itself, 0 when it is static. */
int oowolf_view_refresh_ms(const struct oowolf_view *v, const struct oowolf_action *actions);
