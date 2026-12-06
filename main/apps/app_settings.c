/*
 * "Réglages": the device's settings & hardware test app.
 * Pages slide in from the right; each sub-page lives in settings_*.c
 */
#include "settings.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "display.h"
#include "pmu.h"
#include "audio.h"
#include "sensors.h"
#include "sdkconfig.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_chip_info.h"

#define MAX_PAGES 4
#define HEADER_H  92

typedef struct {
    lv_obj_t *obj;
    void (*on_close)(void);
    st_btn_cb_t btn;
} page_t;

static lv_obj_t *s_root;
static page_t s_pg[MAX_PAGES];
static int s_depth;
static uint32_t s_anim_until;

/* ================================================================== navigation */
static void exec_tx(void *o, int32_t v) { lv_obj_set_style_translate_x(o, v, 0); }
static void hide_done(lv_anim_t *a) { lv_obj_add_flag(a->var, LV_OBJ_FLAG_HIDDEN); }
static void del_done(lv_anim_t *a) { lv_obj_delete(a->var); }

static void slide(lv_obj_t *o, int32_t from, int32_t to, uint32_t ms, lv_anim_completed_cb_t done)
{
    lv_anim_delete(o, exec_tx);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, exec_tx);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, os_path_out_quart);
    if (done) lv_anim_set_completed_cb(&a, done);
    exec_tx(o, from);
    lv_anim_start(&a);
}

static bool nav_busy(void) { return (int32_t)(s_anim_until - lv_tick_get()) > 0; }

static void back_cb(lv_event_t *e) { st_page_pop(); }

lv_obj_t *st_page_push(const char *title, void (*on_close)(void))
{
    if (!s_root || s_depth >= MAX_PAGES) return NULL;
    lv_display_trigger_activity(NULL);
    lv_obj_t *pg = os_make_box(s_root);
    lv_obj_set_size(pg, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(pg, C_BG, 0);
    lv_obj_set_style_bg_opa(pg, LV_OPA_COVER, 0);

    page_t *p = &s_pg[s_depth++];
    p->obj = pg;
    p->on_close = on_close;
    p->btn = NULL;

    lv_obj_t *content = pg;
    if (title) {
        lv_obj_t *back = os_make_box(pg);
        lv_obj_set_size(back, 60, 60);
        lv_obj_set_pos(back, 28, 18);
        lv_obj_set_style_radius(back, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(back, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(back, C_CARD, 0);
        lv_obj_set_style_bg_color(back, C_CARD_PRESS, LV_STATE_PRESSED);
        lv_obj_set_ext_click_area(back, 16);
        lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *ic = os_label(back, &font_m, C_TEXT, ICON_LEFT);
        lv_obj_align(ic, LV_ALIGN_CENTER, -2, 0);

        lv_obj_t *t = os_label(pg, &font_m, C_TEXT, title);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);

        content = os_make_box(pg);
        lv_obj_set_pos(content, 0, HEADER_H);
        lv_obj_set_size(content, SCREEN_W, SCREEN_H - HEADER_H);
    }

    if (s_depth > 1) {
        lv_obj_t *prev = s_pg[s_depth - 2].obj;
        slide(pg, SCREEN_W, 0, 380, NULL);
        slide(prev, 0, -SCREEN_W / 3, 380, hide_done);
        s_anim_until = lv_tick_get() + 400;
    }
    return content;
}

void st_page_pop(void)
{
    if (s_depth <= 1 || nav_busy()) return;
    lv_display_trigger_activity(NULL);
    page_t *p = &s_pg[s_depth - 1];
    if (p->on_close) p->on_close();
    lv_obj_t *obj = p->obj;
    memset(p, 0, sizeof(*p));
    s_depth--;
    os_set_home_indicator(true);
    os_capture_buttons(false);
    os_keep_awake(false);

    lv_obj_t *prev = s_pg[s_depth - 1].obj;
    lv_obj_remove_flag(prev, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    slide(prev, -SCREEN_W / 3, 0, 360, NULL);
    slide(obj, 0, SCREEN_W, 360, del_done);
    s_anim_until = lv_tick_get() + 380;
}

void st_page_set_buttons(st_btn_cb_t cb)
{
    if (s_depth) s_pg[s_depth - 1].btn = cb;
}

/* ================================================================== building blocks */
lv_obj_t *st_list(lv_obj_t *c)
{
    lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(c, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(c, 24, 0);
    lv_obj_set_style_pad_top(c, 6, 0);
    lv_obj_set_style_pad_bottom(c, 90, 0);
    lv_obj_set_style_pad_row(c, 10, 0);
    return c;
}

lv_obj_t *st_group(lv_obj_t *list, const char *title)
{
    if (title) {
        lv_obj_t *cap = os_label(list, &font_s, C_TEXT2, title);
        lv_obj_set_style_pad_left(cap, 22, 0);
        lv_obj_set_style_pad_top(cap, 14, 0);
    }
    lv_obj_t *g = os_make_box(list);
    lv_obj_set_size(g, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(g, 28, 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(g, C_CARD, 0);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(g, 4, 0);
    return g;
}

static void separator(lv_obj_t *g, int inset)
{
    if (lv_obj_get_child_count(g) == 0) return;
    lv_obj_t *s = os_make_box(g);
    lv_obj_set_size(s, LV_PCT(100), 1);
    lv_obj_t *line = os_make_box(s);
    lv_obj_set_size(line, 432 - 8 - inset - 16, 1);
    lv_obj_set_pos(line, inset, 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(line, C_SEP, 0);
}

lv_obj_t *st_row(lv_obj_t *g, const char *icon, uint32_t color, const char *text, const char *value,
                 lv_event_cb_t cb, void *user)
{
    separator(g, 80);
    lv_obj_t *r = os_make_box(g);
    lv_obj_set_size(r, LV_PCT(100), 80);
    lv_obj_set_style_radius(r, 24, 0);
    lv_obj_set_style_bg_color(r, C_CARD_PRESS, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
    if (cb) {
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, user);
    }

    lv_obj_t *b = os_make_box(r);
    lv_obj_set_size(b, 50, 50);
    lv_obj_align(b, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_set_style_radius(b, 15, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_bg_grad_color(b, lv_color_darken(lv_color_hex(color), 50), 0);
    lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
    lv_obj_t *gl = os_label(b, &font_s, C_TEXT, icon);
    lv_obj_center(gl);

    lv_obj_t *t = os_label(r, &font_m, C_TEXT, text);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 80, 0);

    if (cb && !value) {
        lv_obj_t *ch = os_label(r, &font_s, C_TEXT3, ICON_RIGHT);
        lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
    }
    lv_obj_t *v = os_label(r, &font_s, C_TEXT2, value ? value : "");
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -18, 0);
    lv_obj_set_user_data(r, v);
    return r;
}

lv_obj_t *st_row_value(lv_obj_t *row) { return lv_obj_get_user_data(row); }

lv_obj_t *st_slider_row(lv_obj_t *g, const char *lo, const char *hi, int value, lv_event_cb_t cb)
{
    separator(g, 20);
    lv_obj_t *r = os_make_box(g);
    lv_obj_set_size(r, LV_PCT(100), 84);
    lv_obj_t *a = os_label(r, &font_s, C_TEXT2, lo);
    lv_obj_align(a, LV_ALIGN_LEFT_MID, 22, 0);
    lv_obj_t *b = os_label(r, &font_m, C_TEXT2, hi);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, -20, 0);

    lv_obj_t *s = lv_slider_create(r);
    lv_obj_remove_style_all(s);
    lv_obj_set_size(s, 300, 40);
    lv_obj_align(s, LV_ALIGN_CENTER, 2, 0);
    lv_obj_set_style_radius(s, 20, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s, lv_color_hex(0x3A3A3E), 0);
    lv_obj_set_style_radius(s, 20, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(0xF2F2F7), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(0xFFFFFF), LV_PART_INDICATOR | LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(s, 18);
    lv_slider_set_range(s, 0, 100);
    lv_slider_set_value(s, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(s, cb, LV_EVENT_ALL, NULL);
    return s;
}

lv_obj_t *st_button(lv_obj_t *parent, const char *icon, const char *text, uint32_t color, int w,
                    lv_event_cb_t cb)
{
    lv_obj_t *b = os_make_box(parent);
    lv_obj_set_size(b, w, 66);
    lv_obj_set_style_radius(b, 33, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(b, lv_color_darken(lv_color_hex(color), 60), LV_STATE_PRESSED);
    lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = os_label(b, &font_m, C_TEXT, "");
    lv_obj_center(l);
    st_button_set(b, icon, text);
    return b;
}

void st_button_set(lv_obj_t *b, const char *icon, const char *text)
{
    lv_obj_t *l = lv_obj_get_child(b, 0);
    if (icon && text) lv_label_set_text_fmt(l, "%s  %s", icon, text);
    else lv_label_set_text(l, icon ? icon : text ? text : "");
}

lv_obj_t *st_kv(lv_obj_t *g, const char *key, const char *value)
{
    separator(g, 20);
    lv_obj_t *r = os_make_box(g);
    lv_obj_set_size(r, LV_PCT(100), 62);
    lv_obj_t *k = os_label(r, &font_s, C_TEXT2, key);
    lv_obj_align(k, LV_ALIGN_LEFT_MID, 20, 0);
    lv_obj_t *v = os_label(r, &font_s, C_TEXT, value);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -20, 0);
    return v;
}

static void exec_scale(void *o, int32_t v)
{
    lv_obj_set_style_transform_scale(o, v, 0);
}

static void exec_bump(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

void st_pop_anim(lv_obj_t *obj)
{
    /* a scale transform renders the object into an ARGB layer: only for small objects,
       larger ones get a little vertical bounce instead */
    lv_obj_update_layout(obj);
    if (lv_obj_get_width(obj) * lv_obj_get_height(obj) > 7000) {
        lv_anim_delete(obj, exec_bump);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, obj);
        lv_anim_set_exec_cb(&a, exec_bump);
        lv_anim_set_values(&a, -14, 0);
        lv_anim_set_duration(&a, 480);
        lv_anim_set_path_cb(&a, os_path_spring);
        lv_anim_start(&a);
        return;
    }
    lv_obj_set_style_transform_pivot_x(obj, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(obj, LV_PCT(50), 0);
    lv_anim_delete(obj, exec_scale);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, exec_scale);
    lv_anim_set_values(&a, 330, 256);
    lv_anim_set_duration(&a, 420);
    lv_anim_set_path_cb(&a, os_path_spring);
    lv_anim_start(&a);
}

/* ================================================================== main page */
static void bright_cb(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target(e);
    lv_event_code_t c = lv_event_get_code(e);
    int v = lv_slider_get_value(s);
    if (v < 3) v = 3;
    if (c == LV_EVENT_VALUE_CHANGED) os_set_brightness(v, false);
    else if (c == LV_EVENT_RELEASED) os_set_brightness(v, true);
}

static void volume_cb(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target(e);
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_VALUE_CHANGED) {
        os_set_volume(lv_slider_get_value(s), false);
    } else if (c == LV_EVENT_RELEASED) {
        os_set_volume(lv_slider_get_value(s), true);
        audio_beep(880, 120);
    }
}

static void sleep_cb(lv_event_t *e)
{
    lv_obj_t *row = lv_event_get_current_target(e);
    os_set_sleep_idx(os_get_sleep_idx() + 1);
    lv_obj_t *v = st_row_value(row);
    lv_label_set_text(v, os_sleep_label(os_get_sleep_idx()));
    st_pop_anim(v);
}

static void nav_cb(lv_event_t *e)
{
    if (nav_busy()) return;
    void (*fn)(void) = (void (*)(void))lv_event_get_user_data(e);
    if (fn) fn();
}

/* tap twice to confirm */
static lv_timer_t *s_confirm_timer;
static lv_obj_t *s_confirm_row;

static void confirm_reset(lv_timer_t *t)
{
    if (s_confirm_row) lv_label_set_text(st_row_value(s_confirm_row), "");
    s_confirm_row = NULL;
    s_confirm_timer = NULL;
}

static void power_off_now(void) { pmu_power_off(); }
static void restart_now(void) { esp_restart(); }

static void confirm_cb(lv_event_t *e)
{
    lv_obj_t *row = lv_event_get_current_target(e);
    void (*fn)(void) = (void (*)(void))lv_event_get_user_data(e);
    if (s_confirm_row == row) {
        display_set_brightness_raw(0);
        fn();
        return;
    }
    if (s_confirm_timer) {
        lv_timer_t *t = s_confirm_timer;
        confirm_reset(t);
        lv_timer_delete(t);
    }
    s_confirm_row = row;
    lv_obj_t *v = st_row_value(row);
    lv_obj_set_style_text_color(v, C_RED, 0);
    lv_label_set_text(v, "Confirmer ?");
    st_pop_anim(v);
    s_confirm_timer = lv_timer_create(confirm_reset, 3000, NULL);
    lv_timer_set_repeat_count(s_confirm_timer, 1);
}

static void build_main(void)
{
    lv_obj_t *c = st_page_push(NULL, NULL);
    st_list(c);
    lv_obj_set_style_pad_top(c, 34, 0);

    lv_obj_t *title = os_label(c, &font_l, C_TEXT, "Réglages");
    lv_obj_set_style_pad_left(title, 12, 0);
    lv_obj_set_style_pad_bottom(title, 4, 0);

    lv_obj_t *g = st_group(c, "AFFICHAGE");
    st_slider_row(g, ICON_MOON, ICON_SUN, os_get_brightness(), bright_cb);
    st_row(g, ICON_CLOCK, 0x5E5CE6, "Mise en veille", os_sleep_label(os_get_sleep_idx()), sleep_cb, NULL);
    st_row(g, ICON_SCREEN, 0x0A84FF, "Test de l'écran", NULL, nav_cb, (void *)page_screen_test);
    st_row(g, ICON_HAND, 0x40C8E0, "Test tactile", NULL, nav_cb, (void *)page_touch_test);

    g = st_group(c, "SON");
    st_slider_row(g, ICON_VOL_OFF, ICON_VOL_HIGH, os_get_volume(), volume_cb);
    st_row(g, ICON_MIC, 0xFF453A, "Micro & HP", NULL, nav_cb, (void *)page_audio);

    g = st_group(c, "MATÉRIEL");
    st_row(g, ICON_GAMEPAD, 0xFF9F0A, "Boutons", NULL, nav_cb, (void *)page_buttons);
    st_row(g, ICON_COMPASS, 0xBF5AF2, "Gyroscope", NULL, nav_cb, (void *)page_gyro);
    st_row(g, ICON_SD, 0x30D158, "Carte SD", NULL, nav_cb, (void *)page_sd);

    g = st_group(c, "SYSTÈME");
    st_row(g, ICON_CALENDAR, 0xFF375F, "Date et heure", NULL, nav_cb, (void *)page_datetime);
    st_row(g, ICON_BAT_3, 0x30D158, "Batterie & infos", NULL, nav_cb, (void *)page_about);
    st_row(g, ICON_SYNC, 0x636366, "Redémarrer", "", confirm_cb, (void *)restart_now);
    st_row(g, ICON_POWER, 0xFF453A, "Éteindre", "", confirm_cb, (void *)power_off_now);

    lv_obj_t *f = os_label(c, &font_s, C_TEXT3, "aiio OS " CONFIG_APP_PROJECT_VER);
    lv_obj_set_width(f, LV_PCT(100));
    lv_obj_set_style_text_align(f, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(f, 18, 0);
}

/* ================================================================== date & time */
static lv_obj_t *s_r_day, *s_r_mon, *s_r_year, *s_r_hour, *s_r_min;
#define YEAR0 2024

static lv_obj_t *roller(lv_obj_t *parent, const char *opts, int sel, int w, int x, int y)
{
    lv_obj_t *r = lv_roller_create(parent);
    lv_roller_set_options(r, opts, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_style_text_font(r, &font_m, 0);
    lv_obj_set_style_text_color(r, C_TEXT3, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_text_line_space(r, 8, 0);
    lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_bg_color(r, C_CARD, LV_PART_SELECTED);
    lv_obj_set_style_radius(r, 14, LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, C_TEXT, LV_PART_SELECTED);
    lv_obj_set_style_text_font(r, &font_m, LV_PART_SELECTED);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, w);
    lv_obj_set_pos(r, x, y);
    lv_roller_set_selected(r, sel, LV_ANIM_OFF);
    return r;
}

static void dt_save(lv_event_t *e)
{
    static const int mdays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    struct tm t = {0};
    t.tm_year = YEAR0 + lv_roller_get_selected(s_r_year) - 1900;
    t.tm_mon = lv_roller_get_selected(s_r_mon);
    t.tm_mday = lv_roller_get_selected(s_r_day) + 1;
    int y = t.tm_year + 1900;
    int md = mdays[t.tm_mon];
    if (t.tm_mon == 1 && !((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) md = 28;
    if (t.tm_mday > md) t.tm_mday = md;
    t.tm_hour = lv_roller_get_selected(s_r_hour);
    t.tm_min = lv_roller_get_selected(s_r_min);
    t.tm_isdst = -1;
    time_t tt = mktime(&t);   /* fills tm_wday, handles DST */
    localtime_r(&tt, &t);
    rtc_set(&t);
    os_notify(ICON_OK, "Date et heure enregistrées", C_GREEN);
    st_page_pop();
}

void page_datetime(void)
{
    lv_obj_t *c = st_page_push("Date et heure", NULL);
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);

    static char days[31 * 3 + 1], hours[24 * 3 + 1], mins[60 * 3 + 1], years[17 * 5 + 1];
    char *p = days;
    for (int i = 1; i <= 31; i++) p += sprintf(p, i < 31 ? "%02d\n" : "%02d", i);
    p = hours;
    for (int i = 0; i < 24; i++) p += sprintf(p, i < 23 ? "%02d\n" : "%02d", i);
    p = mins;
    for (int i = 0; i < 60; i++) p += sprintf(p, i < 59 ? "%02d\n" : "%02d", i);
    p = years;
    for (int i = 0; i < 17; i++) p += sprintf(p, i < 16 ? "%d\n" : "%d", YEAR0 + i);
    int ysel = t.tm_year + 1900 - YEAR0;
    if (ysel < 0) ysel = 0;
    if (ysel > 16) ysel = 16;

    lv_obj_t *cap = os_label(c, &font_s, C_TEXT2, "DATE");
    lv_obj_set_pos(cap, 46, 0);
    s_r_day = roller(c, days, t.tm_mday - 1, 92, 28, 28);
    s_r_mon = roller(c, "janv.\nfévr.\nmars\navril\nmai\njuin\njuil.\naoût\nsept.\noct.\nnov.\ndéc.",
                     t.tm_mon, 160, 132, 28);
    s_r_year = roller(c, years, ysel, 128, 304, 28);

    cap = os_label(c, &font_s, C_TEXT2, "HEURE");
    lv_obj_set_pos(cap, 46, 166);
    s_r_hour = roller(c, hours, t.tm_hour, 120, 110, 194);
    lv_obj_t *colon = os_label(c, &font_l, C_TEXT, ":");
    lv_obj_set_pos(colon, 234, 228);
    s_r_min = roller(c, mins, t.tm_min, 120, 254, 194);

    /* save button in the header */
    lv_obj_t *pg = lv_obj_get_parent(c);
    lv_obj_t *ok = os_make_box(pg);
    lv_obj_set_size(ok, 60, 60);
    lv_obj_set_pos(ok, SCREEN_W - 28 - 60, 18);
    lv_obj_set_style_radius(ok, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ok, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(ok, C_BLUE, 0);
    lv_obj_set_style_bg_color(ok, lv_color_darken(C_BLUE, 60), LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(ok, 16);
    lv_obj_add_flag(ok, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ok, dt_save, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ic = os_label(ok, &font_m, C_TEXT, ICON_OK);
    lv_obj_center(ic);
}

/* ================================================================== about / battery */
static lv_timer_t *s_about_timer;
static lv_obj_t *s_bat_arc, *s_bat_pct, *s_bat_state, *s_bat_mv, *s_bat_usb;
static lv_obj_t *s_kv_heap, *s_kv_min, *s_kv_up, *s_kv_temp;

static void about_update(lv_timer_t *t)
{
    pmu_status_t st;
    pmu_get_status(&st);
    if (st.battery_present && st.percent >= 0) {
        lv_arc_set_value(s_bat_arc, st.percent);
        lv_label_set_text_fmt(s_bat_pct, "%d%%", st.percent);
        lv_label_set_text_fmt(s_bat_mv, "%d,%02d V", st.battery_mv / 1000, (st.battery_mv % 1000) / 10);
    } else {
        lv_arc_set_value(s_bat_arc, 0);
        lv_label_set_text(s_bat_pct, "--");
        lv_label_set_text(s_bat_mv, "Pas de batterie");
    }
    static const char *cs[] = {"Veille", "Pré-charge", "En charge", "En charge (CV)", "Chargée", "Arrêtée"};
    const char *state = !st.battery_present ? "Sur USB" : st.charging ? cs[st.charge_state < 6 ? st.charge_state : 2]
                      : st.vbus_present ? (st.charge_state == 4 ? "Chargée" : "Branchée") : "Sur batterie";
    lv_label_set_text_fmt(s_bat_state, "%s%s", st.charging ? ICON_BOLT " " : "", state);
    lv_obj_set_style_arc_color(s_bat_arc, st.charging ? C_GREEN : st.percent >= 0 && st.percent < 20 ? C_RED : C_TEXT,
                               LV_PART_INDICATOR);
    if (st.vbus_present)
        lv_label_set_text_fmt(s_bat_usb, "USB %d,%02d V", st.vbus_mv / 1000, (st.vbus_mv % 1000) / 10);
    else
        lv_label_set_text(s_bat_usb, "USB débranché");

    lv_label_set_text_fmt(s_kv_heap, "%u Ko", (unsigned)(esp_get_free_heap_size() / 1024));
    lv_label_set_text_fmt(s_kv_min, "%u Ko", (unsigned)(esp_get_minimum_free_heap_size() / 1024));
    uint32_t s = (uint32_t)(esp_timer_get_time() / 1000000);
    if (s < 3600) lv_label_set_text_fmt(s_kv_up, "%u min %02u s", (unsigned)(s / 60), (unsigned)(s % 60));
    else lv_label_set_text_fmt(s_kv_up, "%u h %02u min", (unsigned)(s / 3600), (unsigned)(s / 60 % 60));
    lv_label_set_text_fmt(s_kv_temp, "%d °C", (int)(st.die_temp_c + 0.5f));
}

static void about_close(void)
{
    if (s_about_timer) lv_timer_delete(s_about_timer);
    s_about_timer = NULL;
}

void page_about(void)
{
    lv_obj_t *c = st_page_push("Batterie & infos", about_close);
    st_list(c);

    lv_obj_t *g = st_group(c, NULL);
    lv_obj_set_height(g, 200);
    s_bat_arc = lv_arc_create(g);
    lv_obj_set_size(s_bat_arc, 160, 160);
    lv_obj_align(s_bat_arc, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_add_flag(s_bat_arc, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_remove_style(s_bat_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_bat_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_rotation(s_bat_arc, 135);
    lv_arc_set_bg_angles(s_bat_arc, 0, 270);
    lv_arc_set_range(s_bat_arc, 0, 100);
    lv_obj_set_style_arc_width(s_bat_arc, 14, 0);
    lv_obj_set_style_arc_width(s_bat_arc, 14, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_bat_arc, C_SEP, 0);
    lv_obj_set_style_arc_rounded(s_bat_arc, true, LV_PART_INDICATOR);
    s_bat_pct = os_label(s_bat_arc, &font_l, C_TEXT, "");
    lv_obj_center(s_bat_pct);

    lv_obj_t *col = os_make_box(g);
    lv_obj_add_flag(col, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(col, 220, 150);
    lv_obj_align(col, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(col, 8, 0);
    s_bat_state = os_label(col, &font_m, C_TEXT, "");
    s_bat_mv = os_label(col, &font_s, C_TEXT2, "");
    s_bat_usb = os_label(col, &font_s, C_TEXT2, "");

    g = st_group(c, "APPAREIL");
    esp_chip_info_t ci;
    esp_chip_info(&ci);
    char buf[48];
    snprintf(buf, sizeof(buf), "ESP32-C6 rév. %d.%d", ci.revision / 100, ci.revision % 100);
    st_kv(g, "Puce", buf);
    st_kv(g, "Processeur", "RISC-V 160 MHz");
    st_kv(g, "Flash", CONFIG_ESPTOOLPY_FLASHSIZE);
    s_kv_heap = st_kv(g, "RAM libre", "");
    s_kv_min = st_kv(g, "RAM min.", "");
    s_kv_up = st_kv(g, "Allumé depuis", "");
    s_kv_temp = st_kv(g, "Temp. PMU", "");
    st_kv(g, "Écran", "AMOLED 480×480");
    st_kv(g, "Capteurs", imu_present() ? (rtc_present() ? "IMU · RTC" : "IMU") : (rtc_present() ? "RTC" : "-"));
    st_kv(g, "Version", "aiio OS " CONFIG_APP_PROJECT_VER);

    about_update(NULL);
    s_about_timer = lv_timer_create(about_update, 1000, NULL);
}

/* ================================================================== app */
static void app_create(lv_obj_t *root)
{
    s_root = root;
    s_depth = 0;
    s_anim_until = 0;
    s_confirm_row = NULL;
    s_confirm_timer = NULL;
    build_main();
}

static void app_destroy(void)
{
    while (s_depth > 0) {
        page_t *p = &s_pg[--s_depth];
        if (p->on_close) p->on_close();
        memset(p, 0, sizeof(*p));
    }
    if (s_confirm_timer) lv_timer_delete(s_confirm_timer);
    s_confirm_timer = NULL;
    s_confirm_row = NULL;
    s_root = NULL;
    os_set_home_indicator(true);
}

static bool app_button(btn_id_t id, btn_ev_t ev, uint32_t held)
{
    if (s_depth && s_pg[s_depth - 1].btn) return s_pg[s_depth - 1].btn(id, ev, held);
    return false;
}

const os_app_t app_settings = {
    .name = "Réglages",
    .icon = ICON_GEAR,
    .color_top = 0x7D7AFF,
    .color_bottom = 0x3634A3,
    .create = app_create,
    .destroy = app_destroy,
    .on_button = app_button,
};
