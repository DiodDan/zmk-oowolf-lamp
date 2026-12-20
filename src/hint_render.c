/*
 * Vertical lamp guide (first draft). Top to bottom:
 *   [power icon]   P      POWER
 *   [sun] up       I
 *   [sun] down     K      BRIGHT
 *   [front light]  J
 *   [rear light]   L      LIGHT
 *   TAP = colour, HOLD = on/off
 * The row of the key being held is inverted. Pairing shows its own screen.
 */
#include "hint_render.h"
#include "font.h"
#include <string.h>

enum { BRIGHTER = 1, POWER, DIMMER, FRONT, REAR, PAIR, UNPAIR };

#define PW 32  /* portrait width */
#define PH 128 /* portrait height */

struct canvas {
    uint8_t *px;
    int w, h;
};

static void put(struct canvas *c, int x, int y, uint8_t v) {
    if (x >= 0 && y >= 0 && x < c->w && y < c->h)
        c->px[y * c->w + x] = v;
}

static void fill(struct canvas *c, int x, int y, int w, int h, uint8_t v) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            put(c, i, j, v);
}

/* Bitmap from rows of '#' and '.', drawn in colour v. */
static void sprite(struct canvas *c, int x, int y, const char *const *rows, int n, uint8_t v) {
    for (int j = 0; j < n; j++)
        for (int i = 0; rows[j][i]; i++)
            if (rows[j][i] == '#')
                put(c, x + i, y + j, v);
}

/* ---- icons ---- */

static const char *const ICON_POWER[] = {
    ".....#.....", "..#..#..#..", ".#...#...#.", "#....#....#", "#....#....#", "#.........#",
    "#.........#", "#.........#", ".#.......#.", "..#.....#..", "...#####...",
};
static const char *const ICON_SUN[] = {
    ".....#.....", ".#...#...#.", "..#.....#..", "....###....", "...#####...", "##.#####.##",
    "...#####...", "....###....", "..#.....#..", ".#...#...#.", ".....#.....",
};
static const char *const ICON_FRONT[] = {
    "###########", "######....#", "######....#", "######....#", "######....#", "######....#",
    "######....#", "######....#", "######....#", "######....#", "###########",
};
static const char *const ICON_REAR[] = {
    "###########", "#....######", "#....######", "#....######", "#....######", "#....######",
    "#....######", "#....######", "#....######", "#....######", "###########",
};
static const char *const ICON_LINK[] = {
    "...........", "..####.....", ".#....#....", "#..####....", "#.#..#.#...", "#.#..#.#..#",
    "...#.#..#.#", "....####..#", "....#....#.", ".....####..", "...........",
};
static const char *const ICON_UNLINK[] = {
    "...........", ".####......", "#....#.....", "#....#..#..", "#....#.#...", ".####......",
    "......####.", "...#.#....#", "..#..#....#", ".....#....#", "......####.",
};
static const char *const ICON_UP[] = {"..#..", ".###.", "#####"};
static const char *const ICON_DOWN[] = {"#####", ".###.", "..#.."};
static const char *const ICON_HALF[] = {".###.", "##..#", "##..#", "##..#", ".###."};
static const char *const ICON_POWER_SMALL[] = {"..#..", "#.#.#", "#.#.#", "#...#", ".###."};

/* ---- tiny 3x5 text ---- */

static void tiny_text(struct canvas *c, int x, int y, const char *s, uint8_t v) {
    for (; *s; s++, x += 4) {
        const uint8_t *g = oowolf_tiny_glyph(*s);
        if (!g)
            continue;
        for (int r = 0; r < 5; r++)
            for (int b = 0; b < 3; b++)
                if (g[r] & (4 >> b))
                    put(c, x + b, y + r, v);
    }
}

static void tiny_center(struct canvas *c, int y, const char *s, uint8_t v) {
    tiny_text(c, (PW - ((int)strlen(s) * 4 - 1)) / 2, y, s, v);
}

/* ---- big 10x14 letters: the 5x7 font doubled ---- */

static uint32_t first_cp(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    uint32_t cp = *p;
    if (cp >= 0xc0 && (p[1] & 0xc0) == 0x80) {
        cp = ((cp & 0x1f) << 6) | (p[1] & 0x3f);
        if (*p >= 0xe0 && (p[2] & 0xc0) == 0x80)
            cp = ((cp & 0x3ff) << 6) | (p[2] & 0x3f);
    }
    return cp;
}

static void big_char(struct canvas *c, int x, int y, uint32_t cp, uint8_t v) {
    const uint8_t *g = oowolf_glyph(cp);
    if (!g)
        g = oowolf_glyph('?');
    for (int r = 0; r < 7; r++)
        for (int b = 0; b < 5; b++)
            if (g[r] & (0x10 >> b))
                fill(c, x + 2 * b, y + 2 * r, 2, 2, v);
}

static void big_number(struct canvas *c, int y, unsigned n, uint8_t v) {
    char d[4];
    int len = 0;
    do {
        d[len++] = (char)('0' + n % 10);
        n /= 10;
    } while (n && len < 3);
    int x = (PW - (len * 12 - 2)) / 2;
    for (int i = len - 1; i >= 0; i--, x += 12)
        big_char(c, x, y, (uint32_t)d[i], v);
}

/* ---- state ---- */

static bool is_service(uint8_t cmd) { return cmd == PAIR || cmd == UNPAIR; }

enum status { NONE, PROGRESS, SENDING, SENT, CANCELLED };

static enum status service_status(const struct oowolf_view *v) {
    if (!is_service(v->command) || !v->accepted)
        return NONE;
    uint32_t special = v->command == PAIR ? OOWOLF_PAIR_SPECIAL_MS : OOWOLF_UNPAIR_SPECIAL_MS;
    uint32_t end = v->command == PAIR ? OOWOLF_PAIR_END_MS : OOWOLF_UNPAIR_END_MS;
    if (v->pressed) {
        if (v->held_ms < special)
            return PROGRESS;
        if (v->held_ms < end)
            return SENDING;
        return v->held_ms < end + OOWOLF_RESULT_MS ? SENT : NONE;
    }
    if (v->since_release_ms >= OOWOLF_RESULT_MS)
        return NONE;
    return v->held_ms < special ? CANCELLED : SENT;
}

bool oowolf_view_visible(const struct oowolf_view *v) {
    return v->mode || service_status(v) != NONE;
}

int oowolf_view_refresh_ms(const struct oowolf_view *v) {
    switch (service_status(v)) {
    case PROGRESS:
    case SENDING:
        return 100;
    case SENT:
    case CANCELLED:
        return 250;
    default:
        return 0;
    }
}

/* ---- screens ---- */

static const struct oowolf_action *find(const struct oowolf_action *a, int n, uint8_t cmd) {
    for (int i = 0; i < n; i++)
        if (a[i].command == cmd)
            return &a[i];
    return NULL;
}

/* One 16 px row: icon, optional arrow, big key legend. Returns the next y. */
static int key_row(struct canvas *c, int y, const struct oowolf_action *a,
                   const struct oowolf_view *v) {
    bool inv = v->mode && v->pressed && v->command == a->command;
    uint8_t ink = inv ? 0 : 1;
    if (inv)
        fill(c, 0, y, PW, 16, 1);
    switch (a->command) {
    case POWER:
        sprite(c, 2, y + 2, ICON_POWER, 11, ink);
        break;
    case BRIGHTER:
        sprite(c, 1, y + 2, ICON_SUN, 11, ink);
        sprite(c, 13, y + 6, ICON_UP, 3, ink);
        break;
    case DIMMER:
        sprite(c, 1, y + 2, ICON_SUN, 11, ink);
        sprite(c, 13, y + 6, ICON_DOWN, 3, ink);
        break;
    case FRONT:
        sprite(c, 2, y + 2, ICON_FRONT, 11, ink);
        break;
    case REAR:
        sprite(c, 2, y + 2, ICON_REAR, 11, ink);
        break;
    }
    big_char(c, 20, y + 1, first_cp(a->key), ink);
    return y + 16;
}

static void guide(struct canvas *c, const struct oowolf_view *v, const struct oowolf_action *a,
                  int n) {
    static const struct {
        uint8_t cmds[2];
        const char *caption;
    } groups[] = {{{POWER, 0}, "POWER"}, {{BRIGHTER, DIMMER}, "BRIGHT"}, {{FRONT, REAR}, "LIGHT"}};
    int y = 1;
    bool light = false;
    for (unsigned g = 0; g < 3; g++) {
        bool any = false;
        for (int k = 0; k < 2; k++) {
            const struct oowolf_action *act =
                groups[g].cmds[k] ? find(a, n, groups[g].cmds[k]) : NULL;
            if (act) {
                y = key_row(c, y, act, v);
                any = true;
                light |= g == 2;
            }
        }
        if (any) {
            tiny_center(c, y + 1, groups[g].caption, 1);
            y += 7 + 2;
        }
    }
    if (light && y + 15 <= PH) {
        /* light keys: tap cycles the colour temperature, hold switches it on or off */
        y = PH - 13;
        fill(c, 2, y - 3, PW - 4, 1, 1);
        tiny_text(c, 2, y, "TAP", 1);
        sprite(c, 18, y, ICON_HALF, 5, 1);
        tiny_text(c, 2, y + 7, "HOLD", 1);
        sprite(c, 20, y + 7, ICON_POWER_SMALL, 5, 1);
    }
}

static void bar(struct canvas *c, int y, int permille) {
    fill(c, 2, y, 28, 1, 1);
    fill(c, 2, y + 6, 28, 1, 1);
    fill(c, 2, y, 1, 7, 1);
    fill(c, 29, y, 1, 7, 1);
    if (permille > 1000)
        permille = 1000;
    if (permille < 0)
        permille = 0;
    fill(c, 4, y + 2, 24 * permille / 1000, 3, 1);
}

static void service(struct canvas *c, const struct oowolf_view *v, enum status s) {
    bool pair = v->command == PAIR;
    uint32_t special = pair ? OOWOLF_PAIR_SPECIAL_MS : OOWOLF_UNPAIR_SPECIAL_MS;
    uint32_t end = pair ? OOWOLF_PAIR_END_MS : OOWOLF_UNPAIR_END_MS;
    sprite(c, 10, 4, pair ? ICON_LINK : ICON_UNLINK, 11, 1);
    tiny_center(c, 18, pair ? "PAIR" : "UNPAIR", 1);
    switch (s) {
    case PROGRESS:
        big_number(c, 32, (special - v->held_ms + 999) / 1000, 1);
        tiny_center(c, 48, "SEC", 1);
        bar(c, 58, (int)(v->held_ms * 1000 / special));
        tiny_center(c, 74, "KEEP", 1);
        tiny_center(c, 80, "HOLDING", 1);
        tiny_center(c, 94, "LET GO", 1);
        tiny_center(c, 100, "= STOP", 1);
        break;
    case SENDING:
        tiny_center(c, 36, "SENDING", 1);
        bar(c, 46, (int)((v->held_ms - special) * 1000 / (end - special)));
        tiny_center(c, 62, "KEEP", 1);
        tiny_center(c, 68, "HOLDING", 1);
        break;
    case SENT:
        tiny_center(c, 36, "SENT", 1);
        tiny_center(c, 52, "CHECK", 1);
        tiny_center(c, 58, "LAMP", 1);
        tiny_center(c, 64, pair ? "FLASH" : "KEYS", 1);
        break;
    case CANCELLED:
        tiny_center(c, 36, "STOPPED", 1);
        break;
    default:
        break;
    }
}

void oowolf_render(uint8_t *fb, int w, int h, int rotation, const struct oowolf_view *v,
                   const struct oowolf_action *actions, int count) {
    static uint8_t portrait[PW * PH];
    bool turn = w > h;
    struct canvas c = turn ? (struct canvas){portrait, PW, PH} : (struct canvas){fb, w, h};
    memset(c.px, 0, (size_t)c.w * c.h);
    enum status s = service_status(v);
    if (s != NONE)
        service(&c, v, s);
    else
        guide(&c, v, actions, count);
    if (!turn)
        return;
    memset(fb, 0, (size_t)w * h);
    for (int y = 0; y < PH && y < w; y++)
        for (int x = 0; x < PW && x < h; x++) {
            uint8_t p = portrait[y * PW + x];
            if (rotation == 270)
                fb[x * w + (w - 1 - y)] = p;
            else
                fb[(h - 1 - x) * w + y] = p;
        }
}
