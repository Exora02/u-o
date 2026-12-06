/* Settings: screen, touch, buttons and gyroscope test pages */
#include "settings.h"
#include <math.h>
#include <stdio.h>
#include "buttons.h"
#include "sensors.h"

static void del_done(lv_anim_t *a) { lv_obj_delete(a->var); }
static void exec_opa(void *o, int32_t v) { lv_obj_set_style_opa(o, v, 0); }
static void exec_ty(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

static void anim(void *var, lv_anim_exec_xcb_t cb, int32_t a, int32_t b, uint32_t ms, uint32_t delay,
                 lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
    lv_anim_t an;
    lv_anim_init(&an);
    lv_anim_set_var(&an, var);
    lv_anim_set_exec_cb(&an, cb);
    lv_anim_set_values(&an, a, b);
    lv_anim_set_duration(&an, ms);
    lv_anim_set_delay(&an, delay);
    lv_anim_set_path_cb(&an, path ? path : os_path_out_quart);
    if (done) lv_anim_set_completed_cb(&an, done);
    lv_anim_start(&an);
}

static lv_obj_t *circle(lv_obj_t *parent, int d, lv_color_t c, lv_opa_t opa)
{
    lv_obj_t *o = os_make_box(parent);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, opa, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

/* ================================================================== screen colours */
static const uint32_t s_cols[] = {0xFFFFFF, 0x000000, 0xFF0000, 0x0000FF, 0x00FF00};
static const char *s_col_names[] = {"Blanc", "Noir", "Rouge", "Bleu", "Vert"};
static int s_col;
static lv_obj_t *s_col_pg, *s_col_chip, *s_col_name;

static void color_apply(bool first)
{
    lv_obj_set_style_bg_color(s_col_pg, lv_color_hex(s_cols[s_col]), 0);
    lv_label_set_text(s_col_name, s_col_names[s_col]);
    lv_anim_delete(s_col_chip, exec_opa);
    lv_obj_set_style_opa(s_col_chip, 255, 0);
    anim(s_col_chip, exec_opa, 255, 0, 500, first ? 2600 : 900, NULL, NULL);
    st_pop_anim(s_col_chip);
}

static void color_event(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_SHORT_CLICKED) {
        s_col = (s_col + 1) % 5;
        color_apply(false);
    } else if (c == LV_EVENT_LONG_PRESSED) {
        lv_indev_wait_release(lv_indev_active());   /* the release must not click the page below */
        st_page_pop();
    }
}

void page_screen_test(void)
{
    lv_obj_t *pg = st_page_push(NULL, NULL);
    s_col_pg = pg;
    s_col = 0;
    lv_obj_add_flag(pg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pg, color_event, LV_EVENT_ALL, NULL);
    os_set_home_indicator(false);
    os_keep_awake(true);

    s_col_chip = os_make_box(pg);
    lv_obj_set_size(s_col_chip, 380, 150);
    lv_obj_center(s_col_chip);
    lv_obj_set_style_radius(s_col_chip, 40, 0);
    lv_obj_set_style_bg_opa(s_col_chip, 200, 0);
    lv_obj_set_style_bg_color(s_col_chip, lv_color_hex(0x1C1C1E), 0);
    lv_obj_remove_flag(s_col_chip, LV_OBJ_FLAG_CLICKABLE);
    s_col_name = os_label(s_col_chip, &font_l, C_TEXT, "");
    lv_obj_align(s_col_name, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_t *h = os_label(s_col_chip, &font_s, C_TEXT2, "Touchez : couleur suivante\nAppui long : quitter");
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -16);
    color_apply(true);
}

/* ================================================================== touch */
#define TRAIL_N 28
static lv_obj_t *s_tc_area, *s_tc_ring, *s_tc_xy, *s_tc_dots[TRAIL_N];
static int s_tc_next;
static lv_point_t s_tc_last;

static void ring_size(void *o, int32_t v)
{
    lv_obj_t *r = o;
    lv_point_t *c = lv_obj_get_user_data(r);
    lv_obj_set_size(r, v, v);
    lv_obj_set_pos(r, c->x - v / 2, c->y - v / 2);
}

static void touch_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED &&
        code != LV_EVENT_PRESS_LOST)
        return;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    lv_area_t a;
    lv_obj_get_coords(s_tc_area, &a);
    p.x -= a.x1;
    p.y -= a.y1;
    static lv_point_t center;
    lv_obj_set_user_data(s_tc_ring, &center);

    if (code == LV_EVENT_PRESSED) {
        center = p;
        lv_anim_delete(s_tc_ring, NULL);
        lv_obj_remove_flag(s_tc_ring, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_opa(s_tc_ring, 255, 0);
        anim(s_tc_ring, ring_size, 20, 96, 380, 0, os_path_spring, NULL);
        s_tc_last = (lv_point_t){-100, -100};
    }
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        center = p;
        ring_size(s_tc_ring, lv_obj_get_width(s_tc_ring));
        lv_label_set_text_fmt(s_tc_xy, "x %d   ·   y %d", (int)(p.x + a.x1), (int)(p.y + a.y1));
        int dx = p.x - s_tc_last.x, dy = p.y - s_tc_last.y;
        if (dx * dx + dy * dy > 14 * 14) {
            s_tc_last = p;
            lv_obj_t *d = s_tc_dots[s_tc_next++ % TRAIL_N];
            lv_anim_delete(d, exec_opa);
            lv_obj_set_pos(d, p.x - 9, p.y - 9);
            lv_obj_remove_flag(d, LV_OBJ_FLAG_HIDDEN);
            anim(d, exec_opa, 255, 0, 900, 0, lv_anim_path_ease_in, NULL);
        }
    } else {
        lv_anim_delete(s_tc_ring, NULL);
        anim(s_tc_ring, ring_size, lv_obj_get_width(s_tc_ring), 150, 420, 0, os_path_out_quart, NULL);
        anim(s_tc_ring, exec_opa, 255, 0, 420, 0, NULL, NULL);
    }
}

void page_touch_test(void)
{
    lv_obj_t *c = st_page_push("Test tactile", NULL);
    s_tc_area = c;
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, touch_event, LV_EVENT_ALL, NULL);

    s_tc_xy = os_label(c, &font_m, C_TEXT2, "Dessinez avec le doigt");
    lv_obj_align(s_tc_xy, LV_ALIGN_TOP_MID, 0, 120);
    for (int i = 0; i < TRAIL_N; i++) {
        s_tc_dots[i] = circle(c, 18, lv_color_hex(0x40C8E0), LV_OPA_COVER);
        lv_obj_add_flag(s_tc_dots[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_tc_ring = circle(c, 96, lv_color_hex(0x40C8E0), LV_OPA_30);
    lv_obj_set_style_border_width(s_tc_ring, 4, 0);
    lv_obj_set_style_border_color(s_tc_ring, lv_color_hex(0x40C8E0), 0);
    lv_obj_add_flag(s_tc_ring, LV_OBJ_FLAG_HIDDEN);
    s_tc_next = 0;
}

/* ================================================================== buttons */
#define COMBO_MS 3000
static const int s_bx[BTN_COUNT] = {120, 240, 360};   /* x of BOOT, PWR, KEY on the top edge */
static const uint32_t s_bcol[BTN_COUNT] = {0x0A84FF, 0xFF9F0A, 0x30D158};
static const char *s_bname[BTN_COUNT] = {"BOOT", "PWR", "KEY"};
static lv_obj_t *s_bt_pg, *s_bt_nub[BTN_COUNT], *s_bt_cnt[BTN_COUNT], *s_bt_digit, *s_bt_ev, *s_bt_hint;
static lv_obj_t *s_bt_arc, *s_bt_arc_lbl;
static lv_timer_t *s_bt_timer;
static int s_bt_count[BTN_COUNT];
static bool s_bt_exiting;

static void ripple_exec(void *o, int32_t v)
{
    lv_obj_t *r = o;
    int cx = (int)(intptr_t)lv_obj_get_user_data(r);
    lv_obj_set_size(r, v, v);
    lv_obj_set_pos(r, cx - v / 2, -v / 2);
    int opa = 255 - v * 255 / 640;
    lv_obj_set_style_border_opa(r, opa < 0 ? 0 : opa, 0);
    lv_obj_set_style_bg_opa(r, (opa < 0 ? 0 : opa) / 6, 0);
}

static void ripple(int i, uint32_t delay, int width)
{
    lv_obj_t *r = os_make_box(s_bt_pg);
    lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(r, width, 0);
    lv_obj_set_style_border_color(r, lv_color_hex(s_bcol[i]), 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(s_bcol[i]), 0);
    lv_obj_set_user_data(r, (void *)(intptr_t)s_bx[i]);
    ripple_exec(r, 10);
    if (delay) {
        lv_obj_set_style_border_opa(r, 0, 0);
        lv_obj_set_style_bg_opa(r, 0, 0);
    }
    anim(r, ripple_exec, 10, 640, 1100, delay, os_path_out_quart, del_done);
}

static void nub_exec(void *o, int32_t v) { lv_obj_set_height(o, v); }

static void show_event(int i, const char *txt)
{
    lv_label_set_text(s_bt_ev, txt);
    lv_obj_set_style_text_color(s_bt_ev, lv_color_hex(s_bcol[i]), 0);
}

static void buttons_exit(lv_timer_t *t)
{
    if (s_bt_timer && s_bt_exiting) st_page_pop();   /* page still open */
}

static void buttons_combo_tick(lv_timer_t *t)
{
    bool both = buttons_is_down(BTN_BOOT) && buttons_is_down(BTN_KEY);
    if (s_bt_exiting) return;
    if (both) {
        uint32_t a = buttons_held_ms(BTN_BOOT), b = buttons_held_ms(BTN_KEY);
        uint32_t h = a < b ? a : b;
        if (lv_obj_has_flag(s_bt_arc, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_remove_flag(s_bt_arc, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_bt_digit, LV_OBJ_FLAG_HIDDEN);
            st_pop_anim(s_bt_arc);
        }
        int v = h * 1000 / COMBO_MS;
        lv_arc_set_value(s_bt_arc, v > 1000 ? 1000 : v);
        int left = (COMBO_MS - (int)h + 999) / 1000;
        lv_label_set_text_fmt(s_bt_arc_lbl, "%d", left < 1 ? 1 : left);
        show_event(1, "Maintenez 1 + 3…");
        if (h >= COMBO_MS) {
            s_bt_exiting = true;
            lv_obj_set_style_arc_color(s_bt_arc, C_GREEN, LV_PART_INDICATOR);
            lv_label_set_text(s_bt_arc_lbl, ICON_OK);
            st_pop_anim(s_bt_arc);
            show_event(2, "Sortie du mode test");
            lv_timer_t *q = lv_timer_create(buttons_exit, 600, NULL);
            lv_timer_set_repeat_count(q, 1);
        }
    } else if (!lv_obj_has_flag(s_bt_arc, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(s_bt_arc, LV_OBJ_FLAG_HIDDEN);
        lv_arc_set_value(s_bt_arc, 0);
    }
}

static bool buttons_page_btn(btn_id_t id, btn_ev_t ev, uint32_t held)
{
    if (s_bt_exiting) return true;
    static char buf[48];
    switch (ev) {
    case BTN_EV_DOWN:
        s_bt_count[id]++;
        lv_label_set_text_fmt(s_bt_cnt[id], "%d", s_bt_count[id]);
        st_pop_anim(s_bt_cnt[id]);
        ripple(id, 0, 8);
        ripple(id, 160, 4);
        lv_anim_delete(s_bt_nub[id], nub_exec);
        anim(s_bt_nub[id], nub_exec, lv_obj_get_height(s_bt_nub[id]), 52, 240, 0, os_path_out_quart, NULL);
        lv_obj_set_style_bg_color(s_bt_nub[id], lv_color_lighten(lv_color_hex(s_bcol[id]), 80), 0);
        lv_obj_remove_flag(s_bt_digit, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_bt_hint, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(s_bt_digit, "%d", id + 1);
        lv_obj_set_style_text_color(s_bt_digit, lv_color_hex(s_bcol[id]), 0);
        lv_anim_delete(s_bt_digit, exec_ty);
        anim(s_bt_digit, exec_ty, -40, 0, 500, 0, os_path_spring, NULL);
        st_pop_anim(s_bt_digit);
        snprintf(buf, sizeof(buf), "%s  appuyé", s_bname[id]);
        show_event(id, buf);
        break;
    case BTN_EV_UP:
        lv_anim_delete(s_bt_nub[id], nub_exec);
        anim(s_bt_nub[id], nub_exec, lv_obj_get_height(s_bt_nub[id]), 32, 500, 0, os_path_spring, NULL);
        lv_obj_set_style_bg_color(s_bt_nub[id], lv_color_hex(s_bcol[id]), 0);
        if (held >= 600) {
            snprintf(buf, sizeof(buf), "%s  appui long · %u,%u s", s_bname[id], (unsigned)(held / 1000),
                     (unsigned)(held % 1000 / 100));
            show_event(id, buf);
        }
        break;
    case BTN_EV_CLICK:
        snprintf(buf, sizeof(buf), "%s  clic · %u ms", s_bname[id], (unsigned)held);
        show_event(id, buf);
        break;
    case BTN_EV_LONG:
        snprintf(buf, sizeof(buf), "%s  appui long…", s_bname[id]);
        show_event(id, buf);
        break;
    }
    return true;
}

static void buttons_close(void)
{
    if (s_bt_timer) lv_timer_delete(s_bt_timer);
    s_bt_timer = NULL;
}

void page_buttons(void)
{
    lv_obj_t *pg = st_page_push(NULL, buttons_close);
    s_bt_pg = pg;
    s_bt_exiting = false;
    os_set_home_indicator(false);
    os_capture_buttons(true);
    os_keep_awake(true);
    st_page_set_buttons(buttons_page_btn);

    for (int i = 0; i < BTN_COUNT; i++) {
        s_bt_count[i] = 0;
        /* the physical button sits right above: a glowing nub on the top edge */
        lv_obj_t *n = os_make_box(pg);
        lv_obj_set_size(n, 92, 32);
        lv_obj_set_pos(n, s_bx[i] - 46, -16);
        lv_obj_set_style_radius(n, 16, 0);
        lv_obj_set_style_bg_opa(n, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(n, lv_color_hex(s_bcol[i]), 0);
        s_bt_nub[i] = n;

        lv_obj_t *l = os_label(pg, &font_m, C_TEXT, "");
        lv_label_set_text_fmt(l, "%d", i + 1);
        lv_obj_align(l, LV_ALIGN_TOP_MID, s_bx[i] - 240, 48);
        lv_obj_t *nm = os_label(pg, &font_s, C_TEXT2, s_bname[i]);
        lv_obj_align(nm, LV_ALIGN_TOP_MID, s_bx[i] - 240, 84);

        lv_obj_t *card = os_make_box(pg);
        lv_obj_set_size(card, 118, 74);
        lv_obj_align(card, LV_ALIGN_TOP_MID, s_bx[i] - 240, 318);
        lv_obj_set_style_radius(card, 22, 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(card, C_CARD, 0);
        lv_obj_t *dot = circle(card, 12, lv_color_hex(s_bcol[i]), LV_OPA_COVER);
        lv_obj_align(dot, LV_ALIGN_LEFT_MID, 18, 0);
        s_bt_cnt[i] = os_label(card, &font_l, C_TEXT, "0");
        lv_obj_align(s_bt_cnt[i], LV_ALIGN_CENTER, 12, 0);
    }

    s_bt_digit = os_label(pg, &font_clock, C_TEXT, "");
    lv_obj_align(s_bt_digit, LV_ALIGN_TOP_MID, 0, 132);
    lv_obj_add_flag(s_bt_digit, LV_OBJ_FLAG_HIDDEN);
    s_bt_hint = os_label(pg, &font_m, C_TEXT2, "Appuyez sur un bouton");
    lv_obj_align(s_bt_hint, LV_ALIGN_TOP_MID, 0, 176);
    s_bt_ev = os_label(pg, &font_s, C_TEXT2, "");
    lv_obj_align(s_bt_ev, LV_ALIGN_TOP_MID, 0, 266);

    s_bt_arc = lv_arc_create(pg);
    lv_obj_set_size(s_bt_arc, 132, 132);
    lv_obj_align(s_bt_arc, LV_ALIGN_TOP_MID, 0, 124);
    lv_obj_remove_style(s_bt_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_bt_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_rotation(s_bt_arc, 270);
    lv_arc_set_bg_angles(s_bt_arc, 0, 360);
    lv_arc_set_range(s_bt_arc, 0, 1000);
    lv_arc_set_value(s_bt_arc, 0);
    lv_obj_set_style_arc_width(s_bt_arc, 12, 0);
    lv_obj_set_style_arc_width(s_bt_arc, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_bt_arc, C_SEP, 0);
    lv_obj_set_style_arc_color(s_bt_arc, C_ORANGE, LV_PART_INDICATOR);
    s_bt_arc_lbl = os_label(s_bt_arc, &font_l, C_TEXT, "3");
    lv_obj_center(s_bt_arc_lbl);
    lv_obj_add_flag(s_bt_arc, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *q = os_label(pg, &font_s, C_TEXT3, "Maintenez 1 + 3 pendant 3 s pour quitter");
    lv_obj_align(q, LV_ALIGN_BOTTOM_MID, 0, -30);

    s_bt_timer = lv_timer_create(buttons_combo_tick, 30, NULL);
}

/* ================================================================== gyroscope */
#define ARENA 264
#define BALL  46
static lv_obj_t *s_gy_ball, *s_gy_txt, *s_gy_arena;
static lv_timer_t *s_gy_timer;
static float s_px, s_py, s_vx, s_vy;
static int s_gy_div;

static void gyro_tick(lv_timer_t *t)
{
    imu_data_t d;
    if (imu_read(&d) != ESP_OK) return;
    if (++s_gy_div < 6) return;              /* let the sensor settle after power-up */
    d.ax = fmaxf(-2, fminf(2, d.ax));
    d.ay = fmaxf(-2, fminf(2, d.ay));
    const float dt = 0.033f, k = 2600.0f;   /* px/s² per g */
    s_vx += -d.ax * k * dt;
    s_vy += -d.ay * k * dt;
    s_vx *= 0.985f;
    s_vy *= 0.985f;
    s_px += s_vx * dt;
    s_py += s_vy * dt;
    const float R = (ARENA - BALL) / 2.0f - 6;
    float r = sqrtf(s_px * s_px + s_py * s_py);
    if (r > R) {
        float nx = s_px / r, ny = s_py / r;
        s_px = nx * R;
        s_py = ny * R;
        float vn = s_vx * nx + s_vy * ny;
        if (vn > 0) {
            s_vx -= 1.55f * vn * nx;
            s_vy -= 1.55f * vn * ny;
            if (vn > 260) lv_obj_set_style_border_color(s_gy_arena, lv_color_hex(0xBF5AF2), 0);
        }
    }
    /* the ball is centre-aligned in the arena: x/y are offsets from the centre */
    lv_obj_set_pos(s_gy_ball, (int)lroundf(s_px), (int)lroundf(s_py));

    if (s_gy_div % 4 == 0) {
        lv_obj_set_style_border_color(s_gy_arena, C_SEP, 0);
        float g = sqrtf(d.ax * d.ax + d.ay * d.ay + d.az * d.az);
        if (g < 0.1f) g = 1;
        float tx = asinf(fmaxf(-1, fminf(1, d.ax / g))) * 57.3f;
        float ty = asinf(fmaxf(-1, fminf(1, d.ay / g))) * 57.3f;
        float w = sqrtf(d.gx * d.gx + d.gy * d.gy + d.gz * d.gz);
        lv_label_set_text_fmt(s_gy_txt, "X %+d°    Y %+d°    %d °/s    %d °C", (int)lroundf(tx), (int)lroundf(ty),
                              (int)lroundf(w), (int)lroundf(d.temp_c));
    }
}

static void gyro_close(void)
{
    if (s_gy_timer) lv_timer_delete(s_gy_timer);
    s_gy_timer = NULL;
    imu_enable(false);
}

void page_gyro(void)
{
    lv_obj_t *c = st_page_push("Gyroscope", gyro_close);
    os_keep_awake(true);

    s_gy_arena = circle(c, ARENA, lv_color_hex(0x0E0E10), LV_OPA_COVER);
    lv_obj_align(s_gy_arena, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_border_width(s_gy_arena, 2, 0);
    lv_obj_set_style_border_color(s_gy_arena, C_SEP, 0);
    lv_obj_t *h = os_make_box(s_gy_arena);
    lv_obj_set_size(h, ARENA - 40, 1);
    lv_obj_center(h);
    lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(h, C_SEP, 0);
    lv_obj_t *v = os_make_box(s_gy_arena);
    lv_obj_set_size(v, 1, ARENA - 40);
    lv_obj_center(v);
    lv_obj_set_style_bg_opa(v, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(v, C_SEP, 0);
    lv_obj_t *target = circle(s_gy_arena, BALL + 18, C_BG, LV_OPA_TRANSP);
    lv_obj_center(target);
    lv_obj_set_style_border_width(target, 2, 0);
    lv_obj_set_style_border_color(target, lv_color_hex(0x48484A), 0);

    s_gy_txt = os_label(c, &font_s, C_TEXT2, "");
    lv_obj_align(s_gy_txt, LV_ALIGN_TOP_MID, 0, 284);

    if (!imu_present() || imu_enable(true) != ESP_OK) {
        lv_label_set_text(s_gy_txt, ICON_WARN "  Capteur QMI8658 introuvable");
        lv_obj_set_style_text_color(s_gy_txt, C_ORANGE, 0);
        return;
    }
    s_gy_ball = circle(s_gy_arena, BALL, lv_color_hex(0xDA8FFF), LV_OPA_COVER);
    lv_obj_set_style_bg_grad_color(s_gy_ball, lv_color_hex(0x7D2AE8), 0);
    lv_obj_set_style_bg_grad_dir(s_gy_ball, LV_GRAD_DIR_VER, 0);
    lv_obj_center(s_gy_ball);
    s_px = s_py = s_vx = s_vy = 0;
    s_gy_div = 0;
    s_gy_timer = lv_timer_create(gyro_tick, 33, NULL);
}
