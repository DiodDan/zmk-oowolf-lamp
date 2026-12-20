#pragma once
#include <stdint.h>
struct oowolf_glyph {
    uint32_t cp;
    uint8_t rows[7];
};
/* 7 rows of 5 bits for a code point, or NULL. Cell is 6x8 with spacing. */
const uint8_t *oowolf_glyph(uint32_t cp);
