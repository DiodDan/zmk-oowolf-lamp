/* Internal interface between the lamp adapter and the OLED hint screen. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

struct oowolf_action {
    uint16_t position;
    uint8_t command; /* tl03_cmd */
    uint8_t profile; /* 0 = A, 1 = B */
    bool enabled;    /* false for PAIR/UNPAIR unless CONFIG_ZMK_OOWOLF_SERVICE */
    const char *key;
    const char *hint; /* NULL: built-in label */
};

extern const struct oowolf_action oowolf_actions[];
extern const uint8_t oowolf_action_count;

/* Called from the event (system work queue) context. Never from the radio ISR. */
void oowolf_hints_mode(bool on);
void oowolf_hints_action(int index, bool pressed, bool accepted);
