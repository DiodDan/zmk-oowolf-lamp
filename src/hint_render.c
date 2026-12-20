/*
 * Lamp-mode screens on a 32x128 portrait canvas.
 *
 * Guide, top to bottom, four blocks split by dotted rules:
 *   power        P
 *   sun up / down    I / K
 *   front / rear light   J / L, then the tap/hold legend
 *   link / unlink    O / Y
 * Holding a key opens its own screen: brightness (rotating sun, streaming
 * chevrons), light (progress ring to the on/off toggle), pairing (ring
 * countdown, then a check or a cross). Every change of picture cross-fades
 * through a 4x4 ordered dither, which reads as a smooth fade on a 1-bit OLED.
 *
 * Everything is a pure function of the view (times since press, release and
 * mode change), so the frame rate does not change the motion.
 */
#include "hint_render.h"
#include "font.h"
#include <string.h>

enum { BRIGHTER = 1, POWER, DIMMER, FRONT, REAR, PAIR, UNPAIR };

#define PW 32  /* portrait width */
#define PH 128 /* portrait height */
#define FRAME_MS 40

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

/* ---- maths: angles are 0..1023 per turn, clockwise from 12 o'clock ---- */

/* sin(a) * 1024, Bhaskara I approximation (error < 0.2%). */
static int isin(int a) {
    a &= 1023;
    int sign = a < 512 ? 1 : -1;
    int x = a & 511; /* 0..511 = 0..pi */
    long long p = (long long)x * (512 - x);
    return sign * (int)(16LL * p * 1024 / (5LL * 512 * 512 - 4 * p));
}
static int icos(int a) { return isin(a + 256); }

/* Angle of (x, y) (y down) clockwise from up, 0..1023. */
static int iangle(int x, int y) {
    int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (!ax && !ay)
        return 0;
    /* atan(t) ~ t * (pi/4 + 0.273 * (1 - t)) on the first octant, in 1/1024 turns */
    int lo = ax < ay ? ax : ay, hi = ax < ay ? ay : ax;
    int t = lo * 1024 / hi;
    int oct = (t * (804 + 279 * (1024 - t) / 1024) / 1024) * 128 / 804;
    int q = ax <= ay ? oct : 256 - oct; /* from the vertical axis */
    if (x >= 0 && y < 0)
        return q;
    if (x >= 0)
        return 512 - q;
    if (y >= 0)
        return 512 + q;
    return (1024 - q) & 1023;
}

/* 0..1024 -> 0..1024 eased in and out (smoothstep). */
static int ease(int t) {
    if (t <= 0)
        return 0;
    if (t >= 1024)
        return 1024;
    return (int)((long long)t * t * (3 * 1024 - 2 * t) / (1024LL * 1024));
}

static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
/* Whether pixel (x, y) is lit at grey level 0..16. */
static bool dither(int x, int y, int level) { return BAYER[y & 3][x & 3] < level; }

/* ---- shapes. Centres are given in half pixels so even sizes centre exactly ---- */

/* Ring between radii r0 and r1 (pixels), centre (cx2/2, cy2/2). Pixels past the
 * clockwise angle `upto` (0..1024) are drawn as a dotted track. */
static void ring(struct canvas *c, int cx2, int cy2, int r0, int r1, int upto, uint8_t v) {
    for (int y = (cy2 - 2 * r1) / 2 - 1; y <= (cy2 + 2 * r1) / 2 + 1; y++)
        for (int x = (cx2 - 2 * r1) / 2 - 1; x <= (cx2 + 2 * r1) / 2 + 1; x++) {
            int dx = 2 * x + 1 - cx2, dy = 2 * y + 1 - cy2;
            int d = dx * dx + dy * dy;
            if (d < 4 * r0 * r0 || d >= 4 * r1 * r1)
                continue;
            if (upto >= 1024 || iangle(dx, dy) < upto)
                put(c, x, y, v);
            else if (((x + y) & 1) == 0 && d >= 4 * (r1 - 1) * (r1 - 1))
                put(c, x, y, v);
        }
}

static void disc(struct canvas *c, int cx2, int cy2, int r, uint8_t v) { ring(c, cx2, cy2, 0, r, 1024, v); }

/* Line with a square pen of `pen` pixels. */
static void line(struct canvas *c, int x0, int y0, int x1, int y1, int pen, uint8_t v) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? y1 - y0 : y0 - y1), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        fill(c, x0, y0, pen, pen, v);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void round_fill(struct canvas *c, int x, int y, int w, int h, uint8_t v) {
    fill(c, x + 1, y, w - 2, h, v);
    fill(c, x, y + 1, 1, h - 2, v);
    fill(c, x + w - 1, y + 1, 1, h - 2, v);
}

/* Power symbol: open ring with a stem, radius r, pen 1 or 2. */
static void power(struct canvas *c, int cx2, int cy2, int r, int pen, uint8_t v) {
    for (int y = (cy2 - 2 * r) / 2 - 1; y <= (cy2 + 2 * r) / 2 + 1; y++)
        for (int x = (cx2 - 2 * r) / 2 - 1; x <= (cx2 + 2 * r) / 2 + 1; x++) {
            int dx = 2 * x + 1 - cx2, dy = 2 * y + 1 - cy2;
            int d = dx * dx + dy * dy;
            if (d >= 4 * r * r || d < 4 * (r - pen) * (r - pen))
                continue;
            int a = iangle(dx, dy);
            if (a < 100 || a > 924) /* gap at the top for the stem */
                continue;
            put(c, x, y, v);
        }
    int sx = (cx2 - pen) / 2;
    fill(c, sx, (cy2 - 2 * r) / 2 - pen / 2, pen, r + 1, v);
}

/* Sun: disc of radius `core`, `n` rays from r_in to r_out, turned by `turn`. */
static void sun(struct canvas *c, int cx2, int cy2, int core, int n, int r_in, int r_out,
                int turn, int pen, uint8_t v) {
    disc(c, cx2, cy2, core, v);
    for (int k = 0; k < n; k++) {
        int a = turn + k * 1024 / n;
        int s = isin(a), co = icos(a);
        int x0 = (cx2 + 2 * r_in * s / 1024) / 2, y0 = (cy2 - 2 * r_in * co / 1024) / 2;
        int x1 = (cx2 + 2 * r_out * s / 1024) / 2, y1 = (cy2 - 2 * r_out * co / 1024) / 2;
        line(c, x0, y0, x1, y1, pen, v);
    }
}

/* Half-filled disc: "colour" (tap changes the colour). */
static void half_disc(struct canvas *c, int cx2, int cy2, int r, uint8_t v) {
    ring(c, cx2, cy2, r - 1, r, 1024, v);
    for (int y = (cy2 - 2 * r) / 2; y <= (cy2 + 2 * r) / 2; y++)
        for (int x = (cx2 - 2 * r) / 2; x <= (cx2 + 2 * r) / 2; x++) {
            int dx = 2 * x + 1 - cx2, dy = 2 * y + 1 - cy2;
            if (dx < 0 && dx * dx + dy * dy < 4 * r * r)
                put(c, x, y, v);
        }
}

/* Outline of a capsule (a segment with radius r), coordinates in 1/16 px. */
static void capsule(struct canvas *c, int ax, int ay, int bx, int by, int r, int pen, uint8_t v) {
    int dx = bx - ax, dy = by - ay;
    long long len2 = (long long)dx * dx + (long long)dy * dy;
    int x0 = (ax < bx ? ax : bx) - r, x1 = (ax < bx ? bx : ax) + r;
    int y0 = (ay < by ? ay : by) - r, y1 = (ay < by ? by : ay) + r;
    long long in = (long long)(r - pen) * (r - pen), out = (long long)r * r;
    for (int y = y0 / 16 - 1; y <= y1 / 16 + 1; y++)
        for (int x = x0 / 16 - 1; x <= x1 / 16 + 1; x++) {
            int px = x * 16 + 8 - ax, py = y * 16 + 8 - ay;
            long long t = len2 ? ((long long)px * dx + (long long)py * dy) * 1024 / len2 : 0;
            if (t < 0)
                t = 0;
            if (t > 1024)
                t = 1024;
            long long ex = px - dx * t / 1024, ey = py - dy * t / 1024;
            long long d = ex * ex + ey * ey;
            if (d >= in && d < out)
                put(c, x, y, v);
        }
}

/* Chain links in a 13k x 13k box: joined (pair) or broken apart (unpair). */
static void chain(struct canvas *c, int x, int y, bool joined, int k, uint8_t v) {
    int o = 16 * k, X = 16 * x, Y = 16 * y; /* 1 px of the 13 px design = o */
    if (joined) {
        capsule(c, X + 3 * o, Y + 10 * o, X + o * 11 / 2, Y + o * 15 / 2, o * 28 / 10, 16 * k, v);
        capsule(c, X + o * 15 / 2, Y + o * 11 / 2, X + 10 * o, Y + 3 * o, o * 28 / 10, 16 * k, v);
    } else {
        capsule(c, X + o * 5 / 2, Y + o * 21 / 2, X + o * 9 / 2, Y + o * 17 / 2, o * 26 / 10, 16 * k,
                v);
        capsule(c, X + o * 17 / 2, Y + o * 9 / 2, X + o * 21 / 2, Y + o * 5 / 2, o * 26 / 10, 16 * k,
                v);
        line(c, x + 4 * k, y + 4 * k, x + 5 * k, y + 5 * k, k, v);
        line(c, x + 8 * k, y + 8 * k, x + 9 * k, y + 9 * k, k, v);
    }
}

/* ---- bitmaps, drawn at 1x or smoothed 2x (EPX) ---- */

/* Monitor light bar. Front: light falls on the desk. Rear: glow behind. */
static const char *const ICON_FRONT[] = {
    "..###########..", ".#.#.......#.#.", "#.#.........#.#", "...............",
    "...#########...", "..#.........#..", "..#.........#..", "..#.........#..",
    "...#########...", ".......#.......", ".....#####.....",
};
static const char *const ICON_REAR[] = {
    "#.#.........#.#", ".#.#.......#.#.", "..###########..", "...............",
    "...#########...", "..#.........#..", "..#.........#..", "..#.........#..",
    "...#########...", ".......#.......", ".....#####.....",
};
static int bitmap_px(const char *const *rows, int n, int x, int y) {
    if (y < 0 || y >= n || x < 0 || !rows[y][0] || x >= (int)strlen(rows[0]))
        return 0;
    return rows[y][x] == '#';
}

static void bitmap(struct canvas *c, int x, int y, const char *const *rows, int n, uint8_t v) {
    for (int j = 0; j < n; j++)
        for (int i = 0; rows[j][i]; i++)
            if (rows[j][i] == '#')
                put(c, x + i, y + j, v);
}

/* Generic 2x EPX/Scale2x of any pixel source: corners of diagonals get rounded. */
typedef int (*pixel_fn)(const void *src, int x, int y);

static void epx2(struct canvas *c, int x0, int y0, int w, int h, pixel_fn f, const void *src,
                 uint8_t v) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int P = f(src, x, y), A = f(src, x, y - 1), B = f(src, x + 1, y);
            int C = f(src, x - 1, y), D = f(src, x, y + 1);
            int p1 = P, p2 = P, p3 = P, p4 = P;
            if (C == A && C != D && A != B)
                p1 = A;
            if (A == B && A != C && B != D)
                p2 = B;
            if (D == C && D != B && C != A)
                p3 = C;
            if (B == D && B != A && D != C)
                p4 = D;
            if (p1)
                put(c, x0 + 2 * x, y0 + 2 * y, v);
            if (p2)
                put(c, x0 + 2 * x + 1, y0 + 2 * y, v);
            if (p3)
                put(c, x0 + 2 * x, y0 + 2 * y + 1, v);
            if (p4)
                put(c, x0 + 2 * x + 1, y0 + 2 * y + 1, v);
        }
}

/* Scale3x (AdvMAME3x). */
static void epx3(struct canvas *c, int x0, int y0, int w, int h, pixel_fn f, const void *src,
                 uint8_t v) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int A = f(src, x - 1, y - 1), B = f(src, x, y - 1), C = f(src, x + 1, y - 1);
            int D = f(src, x - 1, y), E = f(src, x, y), F = f(src, x + 1, y);
            int G = f(src, x - 1, y + 1), H = f(src, x, y + 1), I = f(src, x + 1, y + 1);
            int o[9] = {E, E, E, E, E, E, E, E, E};
            if (B != H && D != F) {
                o[0] = D == B ? D : E;
                o[1] = (D == B && E != C) || (B == F && E != A) ? B : E;
                o[2] = B == F ? F : E;
                o[3] = (D == B && E != G) || (D == H && E != A) ? D : E;
                o[5] = (B == F && E != I) || (H == F && E != C) ? F : E;
                o[6] = D == H ? D : E;
                o[7] = (D == H && E != I) || (H == F && E != G) ? H : E;
                o[8] = H == F ? F : E;
            }
            for (int k = 0; k < 9; k++)
                if (o[k])
                    put(c, x0 + 3 * x + k % 3, y0 + 3 * y + k / 3, v);
        }
}

struct bitmap_src {
    const char *const *rows;
    int n;
};
static int bitmap_fn(const void *s, int x, int y) {
    const struct bitmap_src *b = s;
    return bitmap_px(b->rows, b->n, x, y);
}
static int glyph_fn(const void *s, int x, int y) {
    const uint8_t *g = s;
    if (x < 0 || x >= 5 || y < 0 || y >= 7)
        return 0;
    return (g[y] & (0x10 >> x)) != 0;
}

static void bitmap2(struct canvas *c, int x, int y, const char *const *rows, int n, uint8_t v) {
    struct bitmap_src b = {rows, n};
    epx2(c, x, y, (int)strlen(rows[0]), n, bitmap_fn, &b, v);
}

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

static const uint8_t *glyph(uint32_t cp) {
    const uint8_t *g = oowolf_glyph(cp);
    return g ? g : oowolf_glyph('?');
}

/* 10x14 letter, smoothed. */
static void letter2(struct canvas *c, int x, int y, uint32_t cp, uint8_t v) {
    epx2(c, x, y, 5, 7, glyph_fn, glyph(cp), v);
}
/* 15x21 letter, smoothed, centred. */
static void letter3(struct canvas *c, int y, uint32_t cp, uint8_t v) {
    epx3(c, (PW - 15) / 2, y, 5, 7, glyph_fn, glyph(cp), v);
}

/* ---- state ---- */

static bool is_service(uint8_t cmd) { return cmd == PAIR || cmd == UNPAIR; }
static uint32_t special_ms(uint8_t cmd) {
    return cmd == PAIR ? OOWOLF_PAIR_SPECIAL_MS : OOWOLF_UNPAIR_SPECIAL_MS;
}
static uint32_t end_ms(uint8_t cmd) { return cmd == PAIR ? OOWOLF_PAIR_END_MS : OOWOLF_UNPAIR_END_MS; }

enum status { NONE, PROGRESS, SENDING, SENT, CANCELLED };

static enum status service_status(const struct oowolf_view *v) {
    if (!is_service(v->command) || !v->accepted)
        return NONE;
    uint32_t special = special_ms(v->command), end = end_ms(v->command);
    if (v->pressed) {
        if (v->held_ms < special)
            return PROGRESS;
        if (v->held_ms < end)
            return SENDING;
        return v->held_ms < end + OOWOLF_RESULT_MS ? SENT : NONE;
    }
    if (v->since_release_ms >= OOWOLF_RESULT_MS)
        return NONE;
    if (v->held_ms >= end && v->held_ms + v->since_release_ms >= end + OOWOLF_RESULT_MS)
        return NONE; /* result already shown while the key was held */
    return v->held_ms < special ? CANCELLED : SENT;
}

static bool is_hold_screen(uint8_t cmd) {
    return cmd == BRIGHTER || cmd == DIMMER || cmd == FRONT || cmd == REAR;
}

/* A brightness or light key held in lamp mode: its own screen. */
static bool holding(const struct oowolf_view *v) {
    return v->mode && v->pressed && v->accepted && is_hold_screen(v->command);
}

/* The view as it was `ago` ms earlier (the mode is known only since its last change). */
static struct oowolf_view view_before(const struct oowolf_view *v, uint32_t ago) {
    struct oowolf_view p = *v;
    p.mode_ms = v->mode_ms >= ago ? v->mode_ms - ago : UINT32_MAX / 2;
    if (v->mode_ms < ago)
        p.mode = !v->mode;
    if (!v->command)
        return p;
    if (v->pressed) {
        if (v->held_ms >= ago) {
            p.held_ms = v->held_ms - ago;
        } else {
            p.command = 0;
        }
    } else if (v->since_release_ms >= ago) {
        p.since_release_ms = v->since_release_ms - ago;
    } else if (v->since_release_ms + v->held_ms >= ago) {
        p.pressed = true;
        p.held_ms = v->held_ms - (ago - v->since_release_ms);
        p.since_release_ms = 0;
    } else {
        p.command = 0;
    }
    return p;
}

/* Milliseconds since the picture last switched to another screen or state. */
static uint32_t since_change(const struct oowolf_view *v) {
    uint32_t best = v->mode_ms;
#define CAND(t)                                                                                    \
    do {                                                                                           \
        uint32_t _t = (t);                                                                         \
        if (_t < best)                                                                             \
            best = _t;                                                                             \
    } while (0)
    if (v->command) {
        uint32_t press = v->pressed ? v->held_ms : v->held_ms + v->since_release_ms;
        CAND(press);
        if (!v->pressed)
            CAND(v->since_release_ms);
        if (is_service(v->command) && v->accepted) {
            uint32_t marks[3] = {special_ms(v->command), end_ms(v->command),
                                 end_ms(v->command) + OOWOLF_RESULT_MS};
            for (int i = 0; i < 3; i++)
                if (v->pressed && v->held_ms >= marks[i])
                    CAND(v->held_ms - marks[i]);
            if (!v->pressed && v->since_release_ms >= OOWOLF_RESULT_MS)
                CAND(v->since_release_ms - OOWOLF_RESULT_MS);
        }
        if ((v->command == FRONT || v->command == REAR) && v->pressed &&
            v->held_ms >= OOWOLF_LIGHT_TOGGLE_MS)
            CAND(v->held_ms - OOWOLF_LIGHT_TOGGLE_MS);
    }
#undef CAND
    return best;
}

bool oowolf_view_visible(const struct oowolf_view *v) {
    return v->mode || service_status(v) != NONE || v->mode_ms < OOWOLF_FADE_MS;
}

int oowolf_view_refresh_ms(const struct oowolf_view *v) {
    if (since_change(v) < OOWOLF_FADE_MS)
        return 30;
    if (holding(v)) {
        if (v->command == BRIGHTER || v->command == DIMMER)
            return v->held_ms < OOWOLF_HOLD_ANIM_MS ? FRAME_MS : 0;
        return v->held_ms < OOWOLF_LIGHT_TOGGLE_MS + OOWOLF_FADE_MS ? FRAME_MS : 0;
    }
    switch (service_status(v)) {
    case PROGRESS:
    case SENDING:
        return FRAME_MS;
    case SENT:
    case CANCELLED:
        return 100; /* until the result fades away */
    default:
        return 0;
    }
}

/* ---- guide ---- */

static const struct oowolf_action *find(const struct oowolf_action *a, int n, uint8_t cmd) {
    for (int i = 0; i < n; i++)
        if (a[i].command == cmd)
            return &a[i];
    return NULL;
}

/* Small pictogram in a 15x13 box at (x, y). */
static void pictogram(struct canvas *c, int x, int y, uint8_t cmd, uint8_t ink) {
    int cx2 = 2 * x + 15, cy2 = 2 * y + 13;
    switch (cmd) {
    case POWER:
        power(c, cx2, cy2 + 1, 6, 1, ink);
        break;
    case BRIGHTER:
    case DIMMER:
        sun(c, 2 * x + 11, cy2, 2, 8, 4, 5, 0, 1, ink);
        fill(c, x + 14, y + 3, 1, 8, ink);
        if (cmd == BRIGHTER) {
            line(c, x + 14, y + 3, x + 12, y + 5, 1, ink);
            line(c, x + 14, y + 3, x + 16, y + 5, 1, ink);
        } else {
            line(c, x + 14, y + 10, x + 12, y + 8, 1, ink);
            line(c, x + 14, y + 10, x + 16, y + 8, 1, ink);
        }
        break;
    case FRONT:
        bitmap(c, x, y + 1, ICON_FRONT, 11, ink);
        break;
    case REAR:
        bitmap(c, x, y + 1, ICON_REAR, 11, ink);
        break;
    case PAIR:
    case UNPAIR:
        chain(c, x + 1, y, cmd == PAIR, 1, ink);
        break;
    }
}

/* One 16 px row: pictogram on the left, key legend on the right. */
static void key_row(struct canvas *c, int y, const struct oowolf_action *a,
                    const struct oowolf_view *v) {
    bool inv = v->mode && v->pressed && v->command == a->command;
    uint8_t ink = inv ? 0 : 1;
    if (inv)
        round_fill(c, 0, y, PW, 15, 1);
    pictogram(c, 1, y + 1, a->command, ink);
    letter2(c, 20, y + 1, first_cp(a->key), ink);
}

/* A key press drawn as a pulse: low, high for `len` px, low. 5 px tall. */
static void pulse(struct canvas *c, int x, int y, int len) {
    fill(c, x, y + 4, 2, 1, 1);
    fill(c, x + 2, y, 1, 5, 1);
    fill(c, x + 2, y, len, 1, 1);
    fill(c, x + 1 + len, y, 1, 5, 1);
    fill(c, x + 1 + len, y + 4, 3, 1, 1);
}

static void rule(struct canvas *c, int y) {
    for (int x = 3; x < PW - 3; x += 2)
        put(c, x, y, 1);
}

/* Four blocks: power | brightness | lights (+ tap/hold legend) | pairing. */
static void guide(struct canvas *c, const struct oowolf_view *v, const struct oowolf_action *a,
                  int n) {
    static const uint8_t blocks[4][2] = {
        {POWER, 0}, {BRIGHTER, DIMMER}, {FRONT, REAR}, {PAIR, UNPAIR}};
    int y = 0;
    bool first = true;
    for (int b = 0; b < 4; b++) {
        const struct oowolf_action *row[2] = {NULL, NULL};
        for (int k = 0; k < 2; k++)
            row[k] = blocks[b][k] ? find(a, n, blocks[b][k]) : NULL;
        if (!row[0] && !row[1])
            continue;
        if (!first) {
            rule(c, y + 1);
            y += 2; /* rows keep 1 px of air at their top */
        }
        first = false;
        for (int k = 0; k < 2; k++)
            if (row[k]) {
                key_row(c, y, row[k], v);
                y += 15;
            }
        if (b == 2) {
            /* legend as key-press pulses: short press = colour, long press = on/off */
            static const char *const HALF7[] = {"..###..", ".##..#.", "###...#", "###...#",
                                                "###...#", ".##..#.", "..###.."};
            static const char *const POWER7[] = {"...#...", ".#.#.#.", "#..#..#", "#..#..#",
                                                 "#.....#", ".#...#.", "..###.."};
            pulse(c, 1, y + 2, 4);
            bitmap(c, 23, y + 1, HALF7, 7, 1);
            pulse(c, 1, y + 10, 12);
            bitmap(c, 23, y + 9, POWER7, 7, 1);
            y += 17;
        }
    }
}

/* ---- held-key screens ---- */

#define RING_CY2 (2 * 62)
#define RING_R 15

static void progress_ring(struct canvas *c, int permille) {
    if (permille < 0)
        permille = 0;
    if (permille > 1000)
        permille = 1000;
    ring(c, PW, RING_CY2, RING_R - 2, RING_R, permille * 1024 / 1000, 1);
}

/* Brightness held: a turning sun with breathing rays over a stream of chevrons. */
static void brightness_screen(struct canvas *c, const struct oowolf_view *v, const char *key) {
    bool up = v->command == BRIGHTER;
    uint32_t t = v->held_ms < OOWOLF_HOLD_ANIM_MS ? v->held_ms : OOWOLF_HOLD_ANIM_MS;
    int turn = (int)(t * 1024 / 6000) * (up ? 1 : -1); /* one turn in 6 s */
    int breath = isin((int)(t * 1024 / 900));          /* 0.9 s period */
    int core = up ? 6 : 5;
    int r_out = 11 + (breath + 1024) * 3 / 2048;
    sun(c, PW, 2 * 16, core, 12, core + 3, r_out, turn, 1, 1);

    /* chevrons stream at 30 px/s and fade out at the window edges */
    const int top = 36, bottom = 98, period = 12;
    int shift = (int)(t * 30 / 1000) % period;
    for (int y = top; y < bottom; y++) {
        int edge = y - top < bottom - 1 - y ? y - top : bottom - 1 - y;
        int level = edge >= 10 ? 16 : edge * 16 / 10;
        /* row within the chevron period, moving up or down */
        int r = up ? (y - top + shift) % period : (y - top - shift + 10 * period) % period;
        if (r >= 7)
            continue;
        int arm = up ? r : 6 - r; /* 0 at the tip */
        for (int pen = 0; pen < 3; pen++) {
            int xl = 15 - 2 * arm - pen + 1, xr = 16 + 2 * arm + pen - 1;
            if (dither(xl, y, level))
                put(c, xl, y, 1);
            if (dither(xr, y, level))
                put(c, xr, y, 1);
        }
    }
    letter3(c, 104, first_cp(key), 1);
}

/* Light held: the lamp, a ring filling up to the on/off toggle. */
static void light_screen(struct canvas *c, const struct oowolf_view *v, const char *key) {
    bitmap2(c, 1, 4, v->command == FRONT ? ICON_FRONT : ICON_REAR, 11, 1);
    int p = (int)(v->held_ms * 1000 / OOWOLF_LIGHT_TOGGLE_MS);
    progress_ring(c, ease(p * 1024 / 1000) * 1000 / 1024);
    if (v->held_ms >= OOWOLF_LIGHT_TOGGLE_MS)
        power(c, PW, RING_CY2, 8, 2, 1);
    else
        half_disc(c, PW, RING_CY2, 8, 1);
    letter3(c, 98, first_cp(key), 1);
}

/* Pairing and unpairing: ring countdown to the special packet, then the result. */
static void service_screen(struct canvas *c, const struct oowolf_view *v, enum status s,
                           const char *key) {
    uint32_t special = special_ms(v->command), end = end_ms(v->command);
    chain(c, 3, 3, v->command == PAIR, 2, 1);
    switch (s) {
    case PROGRESS: {
        progress_ring(c, (int)(v->held_ms * 1000 / special));
        unsigned left = (special - v->held_ms + 999) / 1000;
        epx2(c, 11, 62 - 7, 5, 7, glyph_fn, glyph('0' + (left > 9 ? 9 : left)), 1);
        break;
    }
    case SENDING: {
        progress_ring(c, (int)((v->held_ms - special) * 1000 / (end - special)));
        /* the lamp inside, its rays pulsing slowly */
        int pulse = isin((int)((v->held_ms - special) * 1024 / 1200));
        bitmap(c, 9, 56, ICON_FRONT + 4, 7, 1);
        if (pulse > 0) {
            fill(c, 11, 53, 11, 1, 1);
            line(c, 10, 52, 8, 50, 1, 1);
            line(c, 22, 52, 24, 50, 1, 1);
        }
        break;
    }
    case SENT:
        progress_ring(c, 1000);
        line(c, 9, 62, 13, 66, 2, 1);
        line(c, 13, 66, 22, 57, 2, 1);
        break;
    case CANCELLED:
        ring(c, PW, RING_CY2, RING_R - 1, RING_R, 0, 1);
        line(c, 10, 56, 20, 66, 2, 1);
        line(c, 20, 56, 10, 66, 2, 1);
        break;
    default:
        break;
    }
    if (key && (s == PROGRESS || s == SENDING))
        letter3(c, 98, first_cp(key), 1);
}

static void draw(struct canvas *c, const struct oowolf_view *v,
                 const struct oowolf_action *actions, int count) {
    memset(c->px, 0, (size_t)c->w * c->h);
    if (!v->mode && service_status(v) == NONE)
        return; /* blank: the overlay is fading out */
    enum status s = service_status(v);
    const struct oowolf_action *act = v->command ? find(actions, count, v->command) : NULL;
    if (s != NONE)
        service_screen(c, v, s, act ? act->key : NULL);
    else if (holding(v) && act && (v->command == BRIGHTER || v->command == DIMMER))
        brightness_screen(c, v, act->key);
    else if (holding(v) && act)
        light_screen(c, v, act->key);
    else
        guide(c, v, actions, count);
}

void oowolf_render(uint8_t *fb, int w, int h, int rotation, const struct oowolf_view *v,
                   const struct oowolf_action *actions, int count) {
    static uint8_t now_px[PW * PH], old_px[PW * PH];
    struct canvas now = {now_px, PW, PH}, old = {old_px, PW, PH};
    draw(&now, v, actions, count);
    uint32_t since = since_change(v);
    if (since < OOWOLF_FADE_MS) {
        struct oowolf_view before = view_before(v, since + 1);
        draw(&old, &before, actions, count);
        int level = ease((int)(since * 1024 / OOWOLF_FADE_MS)) * 16 / 1024;
        for (int y = 0; y < PH; y++)
            for (int x = 0; x < PW; x++)
                if (!dither(x, y, level))
                    now_px[y * PW + x] = old_px[y * PW + x];
    }
    memset(fb, 0, (size_t)w * h);
    bool turn = w > h;
    for (int y = 0; y < PH; y++)
        for (int x = 0; x < PW; x++) {
            uint8_t p = now_px[y * PW + x];
            if (!turn) {
                if (x < w && y < h)
                    fb[y * w + x] = p;
            } else if (y < w && x < h) {
                if (rotation == 270)
                    fb[x * w + (w - 1 - y)] = p;
                else
                    fb[(h - 1 - x) * w + y] = p;
            }
        }
}
