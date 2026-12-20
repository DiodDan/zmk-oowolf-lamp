#include "hint_render.h"
#include "font.h"
#include <stdio.h>
#include <string.h>

/* Command values, see dt-bindings/zmk/oowolf_lamp.h */
enum { BRIGHTER = 1, POWER, DIMMER, FRONT, REAR, PAIR, UNPAIR };

#define CW 6 /* cell width */
#define CH 8 /* cell height */
#define MAX_ITEMS 40
#define TEXT 48

struct item {
    char text[TEXT];
    uint32_t mask; /* actions highlighted with this item */
};

/* ---- UTF-8 ---- */

static uint32_t next_cp(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (extra)
        c &= 0x3f >> extra;
    while (extra-- && (*p & 0xc0) == 0x80)
        c = (c << 6) | (*p++ & 0x3f);
    *s = (const char *)p;
    return c;
}

static int cells(const char *s) {
    int n = 0;
    while (*s) {
        next_cp(&s);
        n++;
    }
    return n;
}

/* ---- drawing ---- */

struct canvas {
    uint8_t *fb;
    int w, h;
};

static void fill(struct canvas *c, int x, int y, int w, int h, uint8_t v) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && j >= 0 && i < c->w && j < c->h)
                c->fb[j * c->w + i] = v;
}

/* Text at cell (col,row), at most max cells. Inverted draws paper on ink. */
static void text(struct canvas *c, int col, int row, int max, const char *s, bool inverted) {
    int x = col * CW, y = row * CH;
    int n = 0;
    while (*s && n < max) {
        uint32_t cp = next_cp(&s);
        const uint8_t *g = oowolf_glyph(cp);
        if (!g)
            g = oowolf_glyph('?');
        if (inverted)
            fill(c, x - (n == 0 ? 1 : 0), y, CW + (n == 0 ? 1 : 0), CH, 1);
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 5; b++)
                if (g[r] & (0x10 >> b)) {
                    int px = x + b, py = y + r;
                    if (px < c->w && py < c->h)
                        c->fb[py * c->w + px] = inverted ? 0 : 1;
                }
        x += CW;
        n++;
    }
}

static void bar(struct canvas *c, int col, int row, int width_cells, int permille) {
    int x = col * CW, y = row * CH + 1, w = width_cells * CW - 2, h = CH - 3;
    fill(c, x, y, w, 1, 1);
    fill(c, x, y + h - 1, w, 1, 1);
    fill(c, x, y, 1, h, 1);
    fill(c, x + w - 1, y, 1, h, 1);
    if (permille > 1000)
        permille = 1000;
    fill(c, x + 2, y + 2, (w - 4) * permille / 1000, h - 4, 1);
}

/* ---- labels ---- */

static char profile_letter(const struct oowolf_action *a) { return a->profile ? 'B' : 'A'; }

static const char *label(const struct oowolf_action *a, bool narrow) {
    switch (a->command) {
    case POWER:
        return "ВКЛ";
    case FRONT:
        return narrow ? "ПЕР" : "ПЕРЕД";
    case REAR:
        return "ТЫЛ";
    case PAIR:
        return narrow ? "СВЗ" : "СВЯЗЬ";
    case UNPAIR:
        return "\xee\x80\x80"; /* broken chain U+E000 */
    default:
        return "";
    }
}

static void action_text(char *out, const struct oowolf_action *a, bool narrow) {
    char p = profile_letter(a);
    if (a->hint) {
        snprintf(out, TEXT, "%s %s", a->key, a->hint);
        return;
    }
    switch (a->command) {
    case BRIGHTER:
        snprintf(out, TEXT, "%s %c+", a->key, p);
        break;
    case DIMMER:
        snprintf(out, TEXT, "%s %c-", a->key, p);
        break;
    case PAIR:
        if (narrow)
            snprintf(out, TEXT, "%s %s", a->key, label(a, true));
        else
            snprintf(out, TEXT, "%s %s %c 9с", a->key, label(a, false), p);
        break;
    case UNPAIR:
        snprintf(out, TEXT, narrow ? "%s %s%c" : "%s %s%c 13с", a->key, label(a, narrow), p);
        break;
    default:
        if (a->profile)
            snprintf(out, TEXT, "%s %s B", a->key, label(a, narrow));
        else
            snprintf(out, TEXT, "%s %s", a->key, label(a, narrow));
    }
}

static int find(const struct oowolf_action *actions, int count, int command, int profile,
                uint32_t used) {
    for (int i = 0; i < count; i++)
        if (actions[i].enabled && !(used & (1u << i)) && actions[i].command == command &&
            actions[i].profile == profile && !actions[i].hint)
            return i;
    return -1;
}

static int build_items(struct item *items, const struct oowolf_action *actions, int count,
                       bool narrow, bool help, bool extra) {
    int n = 0;
    uint32_t used = 0;
    /* Brightness pairs first: "I/K A+-" */
    if (!narrow)
        for (int p = 0; p < 2; p++) {
            int up = find(actions, count, BRIGHTER, p, used);
            int down = find(actions, count, DIMMER, p, used);
            if (up >= 0 && down >= 0) {
                used |= (1u << up) | (1u << down);
                snprintf(items[n].text, TEXT, "%s/%s %c+-", actions[up].key, actions[down].key,
                         p ? 'B' : 'A');
                items[n++].mask = (1u << up) | (1u << down);
            }
        }
    /* Then everything else in the order: power, brightness, light, service. */
    static const int order[] = {POWER, BRIGHTER, DIMMER, FRONT, REAR, PAIR, UNPAIR};
    char light_keys[16] = "";
    for (unsigned o = 0; o < sizeof(order) / sizeof(order[0]); o++) {
        if (order[o] == PAIR && help && light_keys[0] && n < MAX_ITEMS) {
            snprintf(items[n].text, TEXT, "%s ТАП ЦВЕТ ДЕРЖ ВКЛ", light_keys);
            items[n++].mask = 0;
        }
        for (int i = 0; i < count && n < MAX_ITEMS; i++) {
            if (!actions[i].enabled || (used & (1u << i)) || actions[i].command != order[o])
                continue;
            used |= 1u << i;
            action_text(items[n].text, &actions[i], narrow);
            items[n++].mask = 1u << i;
            if (order[o] == FRONT || order[o] == REAR) {
                size_t l = strlen(light_keys);
                snprintf(light_keys + l, sizeof(light_keys) - l, "%s%s", l ? "/" : "", actions[i].key);
            }
        }
    }
    if (extra && n + 2 <= MAX_ITEMS) {
        snprintf(items[n].text, TEXT, "ДЕРЖИ +- = ПЛАВНО");
        items[n++].mask = 0;
        snprintf(items[n].text, TEXT, "ОТПУСТИ ТРИГГЕР=ВЫХОД");
        items[n++].mask = 0;
    }
    return n;
}

/* Greedy flow into rows. Returns rows used, or -1 when it does not fit. */
static int flow(const struct item *items, int n, int cols, int rows, int *row_of, int *col_of,
                bool truncate) {
    int row = 0, col = 0;
    for (int i = 0; i < n; i++) {
        row_of[i] = -1;
    }
    for (int i = 0; i < n; i++) {
        int len = cells(items[i].text);
        if (len > cols) {
            if (!truncate)
                return -1;
            len = cols;
        }
        if (col && col + 1 + len > cols) {
            row++;
            col = 0;
        }
        if (row >= rows)
            return truncate ? rows : -1;
        if (col)
            col++;
        row_of[i] = row;
        col_of[i] = col;
        col += len;
    }
    return n ? row + 1 : 0;
}

/* ---- status ---- */

static bool is_service(const struct oowolf_action *a) {
    return a->command == PAIR || a->command == UNPAIR;
}

static void service_times(const struct oowolf_action *a, uint32_t *special, uint32_t *end) {
    *special = a->command == PAIR ? OOWOLF_PAIR_SPECIAL_MS : OOWOLF_UNPAIR_SPECIAL_MS;
    *end = a->command == PAIR ? OOWOLF_PAIR_END_MS : OOWOLF_UNPAIR_END_MS;
}

enum status { NONE, HOLD, BUSY_TOO_FAST, SERVICE_PROGRESS, SERVICE_SENDING, SERVICE_SENT,
              SERVICE_CANCELLED };

static enum status status_of(const struct oowolf_view *v, const struct oowolf_action *actions) {
    if (v->active < 0)
        return NONE;
    const struct oowolf_action *a = &actions[v->active];
    if (!v->accepted)
        return v->pressed ? BUSY_TOO_FAST : NONE;
    if (!is_service(a))
        return v->pressed && v->mode ? HOLD : NONE;
    uint32_t special, end;
    service_times(a, &special, &end);
    if (v->pressed && v->mode) {
        if (v->held_ms < special)
            return SERVICE_PROGRESS;
        if (v->held_ms < end)
            return SERVICE_SENDING;
        return v->held_ms < end + OOWOLF_RESULT_MS ? SERVICE_SENT : NONE;
    }
    if (v->since_release_ms >= OOWOLF_RESULT_MS)
        return NONE;
    return v->held_ms < special ? SERVICE_CANCELLED : SERVICE_SENT;
}

bool oowolf_view_visible(const struct oowolf_view *v, const struct oowolf_action *actions) {
    enum status s = status_of(v, actions);
    return v->mode || s == SERVICE_SENT || s == SERVICE_CANCELLED;
}

int oowolf_view_refresh_ms(const struct oowolf_view *v, const struct oowolf_action *actions) {
    switch (status_of(v, actions)) {
    case SERVICE_PROGRESS:
    case SERVICE_SENDING:
        return 100;
    case SERVICE_SENT:
    case SERVICE_CANCELLED:
        return 250;
    default:
        return 0;
    }
}

static void status_rows(struct canvas *c, int cols, int rows, const struct oowolf_view *v,
                        const struct oowolf_action *actions, enum status s) {
    const struct oowolf_action *a = &actions[v->active];
    char line[TEXT];
    char p = profile_letter(a);
    int r1 = rows - 1, r0 = rows - 2;
    const char *what = a->command == PAIR ? "СВЯЗЬ" : "ОТВЯЗ";
    switch (s) {
    case HOLD:
        fill(c, 0, r1 * CH, c->w, CH, 0);
        switch (a->command) {
        case BRIGHTER:
            snprintf(line, TEXT, "%c ЯРЧЕ \xe2\x96\xb2 ПЛАВНО", p);
            break;
        case DIMMER:
            snprintf(line, TEXT, "%c ТЕМНЕЕ \xe2\x96\xbc ПЛАВНО", p);
            break;
        case FRONT:
            snprintf(line, TEXT, "%s%sПЕРЕД: ЦВЕТ 2с=ВКЛ", a->profile ? "B" : "",
                     a->profile ? " " : "");
            break;
        case REAR:
            snprintf(line, TEXT, "%s%sТЫЛ: ЦВЕТ 2с=ВКЛ", a->profile ? "B" : "",
                     a->profile ? " " : "");
            break;
        default:
            snprintf(line, TEXT, "%c ПИТАНИЕ", p);
        }
        text(c, 0, r1, cols, line, true);
        return;
    case BUSY_TOO_FAST:
        fill(c, 0, r1 * CH, c->w, CH, 0);
        text(c, 0, r1, cols, "ПАУЗА, ПОВТОРИ", true);
        return;
    default:
        break;
    }
    if (rows < 2)
        return;
    fill(c, 0, r0 * CH, c->w, 2 * CH, 0);
    uint32_t special, end;
    service_times(a, &special, &end);
    switch (s) {
    case SERVICE_PROGRESS: {
        snprintf(line, TEXT, "%c %s ОТПУСК=ОТМЕНА", p, what);
        text(c, 0, r0, cols, line, true);
        uint32_t left = (special - v->held_ms + 999) / 1000;
        snprintf(line, TEXT, "%2uс", (unsigned)left);
        int lw = cells(line);
        bar(c, 0, r1, cols - lw - 1, (int)(v->held_ms * 1000 / special));
        text(c, cols - lw, r1, lw, line, false);
        break;
    }
    case SERVICE_SENDING:
        snprintf(line, TEXT, "%c %s ОТПУСК=ОТМЕНА", p, what);
        text(c, 0, r0, cols, line, true);
        bar(c, 0, r1, 4, (int)((v->held_ms - special) * 1000 / (end - special)));
        text(c, 5, r1, cols - 5, "ПЕРЕДАЮ...", false);
        break;
    case SERVICE_SENT:
        snprintf(line, TEXT, "%c %s ПЕРЕДАНО", p, what);
        text(c, 0, r0, cols, line, true);
        text(c, 0, r1, cols,
             a->command == PAIR ? "ПРОВЕРЬ ВСПЫШКУ ЛАМПЫ" : "ПРОВЕРЬ КНОПКИ B", false);
        break;
    case SERVICE_CANCELLED:
        snprintf(line, TEXT, "%c %s", p, what);
        text(c, 0, r0, cols, line, true);
        text(c, 0, r1, cols, "ОТМЕНЕНО", false);
        break;
    default:
        break;
    }
}

void oowolf_render(uint8_t *fb, int w, int h, const struct oowolf_view *v,
                   const struct oowolf_action *actions, int count) {
    struct canvas c = {fb, w, h};
    memset(fb, 0, (size_t)w * h);
    int cols = w / CW, rows = h / CH;
    static struct item items[MAX_ITEMS];
    int row_of[MAX_ITEMS], col_of[MAX_ITEMS];
    int n = 0, used = -1;
    bool narrow = cols < 12;
    /* Richest layout that fits without scrolling. */
    const bool passes[][3] = {{false, true, true}, {false, true, false}, {false, false, false},
                              {true, false, false}};
    for (unsigned p = 0; p < 4 && used < 0; p++) {
        bool nar = narrow || passes[p][0];
        n = build_items(items, actions, count, nar, passes[p][1], passes[p][2] && rows >= 7);
        used = flow(items, n, cols, rows, row_of, col_of, p == 3);
    }
    for (int i = 0; i < n; i++) {
        if (row_of[i] < 0)
            continue;
        bool inv = v->active >= 0 && (items[i].mask & (1u << v->active)) && v->pressed;
        text(&c, col_of[i], row_of[i], cols - col_of[i], items[i].text, inv);
    }
    enum status s = status_of(v, actions);
    if (s != NONE && rows >= 2)
        status_rows(&c, cols, rows, v, actions, s);
}
