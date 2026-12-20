/*
 * Lamp key guide on the OLED. Shown over the normal status screen (LVGL top
 * layer) while lamp mode is held, then removed so the stock screen and its
 * blanking timer continue unchanged. All LVGL calls run in the ZMK display
 * work queue.
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <lvgl.h>

#include <zmk/display.h>

#include "hint_render.h"
#include "lamp.h"

LOG_MODULE_DECLARE(oowolf_lamp, CONFIG_ZMK_LOG_LEVEL);

#define MAX_PIXELS (128 * 64)

static struct k_spinlock lock;
static struct {
    bool mode, pressed, accepted;
    uint8_t command;
    int64_t pressed_at, released_at, mode_at;
} st = {.mode_at = -1000000};

#if IS_ENABLED(CONFIG_ZMK_OOWOLF_HINTS_ROTATE_270)
#define ROTATION 270
#else
#define ROTATION 90
#endif

static lv_obj_t *canvas;
static lv_color_t pixels[MAX_PIXELS];
static uint8_t fb[MAX_PIXELS];
static int width, height;

static void refresh(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(refresh_work, refresh);

static struct oowolf_view snapshot(void) {
    int64_t now = k_uptime_get();
    struct oowolf_view v;
    k_spinlock_key_t key = k_spin_lock(&lock);
    v.mode = st.mode;
    v.command = st.command;
    v.pressed = st.pressed;
    v.accepted = st.accepted;
    v.mode_ms = (uint32_t)MIN(now - st.mode_at, 1000000);
    if (st.command) {
        int64_t until = st.pressed ? now : st.released_at;
        v.held_ms = (uint32_t)MAX(0, until - st.pressed_at);
        v.since_release_ms = st.pressed ? 0 : (uint32_t)MAX(0, now - st.released_at);
    } else {
        v.held_ms = v.since_release_ms = 0;
    }
    k_spin_unlock(&lock, key);
    return v;
}

static bool ensure_canvas(void) {
    if (canvas)
        return true;
    width = lv_disp_get_hor_res(NULL);
    height = lv_disp_get_ver_res(NULL);
    if (width <= 0 || height <= 0 || width * height > MAX_PIXELS) {
        LOG_WRN("lamp guide: unsupported display %dx%d", width, height);
        return false;
    }
    canvas = lv_canvas_create(lv_layer_top());
    lv_canvas_set_buffer(canvas, pixels, width, height, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(canvas, 0, 0);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    return true;
}

static void refresh(struct k_work *work) {
    if (!zmk_display_is_initialized() || !ensure_canvas())
        return;
    struct oowolf_view v = snapshot();
    if (!oowolf_view_visible(&v)) {
        lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    /* Follow the colours of the current screen, so ZMK_DISPLAY_INVERT is honoured. */
    lv_obj_t *scr = lv_scr_act();
    lv_color_t ink = lv_obj_get_style_text_color(scr, LV_PART_MAIN);
    lv_color_t paper = lv_obj_get_style_bg_color(scr, LV_PART_MAIN);
    if (lv_color_to32(ink) == lv_color_to32(paper)) {
        ink = lv_color_black();
        paper = lv_color_white();
    }
    oowolf_render(fb, width, height, ROTATION, &v, oowolf_actions, oowolf_action_count);
    for (int i = 0; i < width * height; i++)
        pixels[i] = fb[i] ? ink : paper;
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(canvas);
    lv_obj_invalidate(canvas);
    int next = oowolf_view_refresh_ms(&v);
    if (next)
        k_work_reschedule_for_queue(zmk_display_work_q(), &refresh_work, K_MSEC(next));
}

static void kick(void) {
    k_work_reschedule_for_queue(zmk_display_work_q(), &refresh_work, K_NO_WAIT);
}

void oowolf_hints_mode(bool on) {
    int64_t now = k_uptime_get();
    k_spinlock_key_t key = k_spin_lock(&lock);
    if (st.mode != on)
        st.mode_at = now;
    st.mode = on;
    k_spin_unlock(&lock, key);
    kick();
}

void oowolf_hints_command(uint8_t command, bool pressed, bool accepted) {
    int64_t now = k_uptime_get();
    k_spinlock_key_t key = k_spin_lock(&lock);
    if (pressed) {
        st.command = command;
        st.pressed = true;
        st.accepted = accepted;
        st.pressed_at = now;
    } else if (command == st.command && st.pressed) {
        st.pressed = false;
        st.released_at = now;
    }
    k_spin_unlock(&lock, key);
    kick();
}
