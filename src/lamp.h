/* Internal interface between the lamp adapter and the OLED guide. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* One key of lamp mode. command uses the OOWOLF_* values. */
struct oowolf_action {
    uint16_t position;
    uint8_t command;
    const char *key;
};

extern const struct oowolf_action oowolf_actions[];
extern const uint8_t oowolf_action_count;

/* Called from thread context, never from the radio ISR. */
void oowolf_hints_mode(bool on);
void oowolf_hints_command(uint8_t command, bool pressed, bool accepted);
