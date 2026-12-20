/* Pure rendering of the lamp guide into a 1 byte per pixel buffer.
 * No Zephyr or LVGL dependency, so it also runs on a host for previews. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lamp.h"

struct oowolf_view {
    bool mode;        /* lamp mode held */
    uint8_t command;  /* last command pressed (OOWOLF_*), 0 none */
    bool pressed;     /* its key is still down */
    bool accepted;    /* the press started a transmission */
    uint32_t held_ms; /* press to release, or to now while pressed */
    uint32_t since_release_ms;
};

/* Pairing timeline of the v9 sequence, ms from the key press. */
#define OOWOLF_PAIR_SPECIAL_MS 3286
#define OOWOLF_PAIR_END_MS 8300
#define OOWOLF_UNPAIR_SPECIAL_MS 8270
#define OOWOLF_UNPAIR_END_MS 13000
#define OOWOLF_RESULT_MS 4000

/* The guide is drawn upright on a 32x128 portrait canvas. On a landscape
 * display it is turned by `rotation` (90: top at the left edge, 270: top at
 * the right edge). fb[y * w + x] = 1 for a lit pixel. */
void oowolf_render(uint8_t *fb, int w, int h, int rotation, const struct oowolf_view *v,
                   const struct oowolf_action *actions, int count);
/* Whether the overlay should be on screen. */
bool oowolf_view_visible(const struct oowolf_view *v);
/* Milliseconds until the picture changes by itself, 0 when it is static. */
int oowolf_view_refresh_ms(const struct oowolf_view *v);
