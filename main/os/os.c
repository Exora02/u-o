/*
 * aiio OS: launcher, app open/close animations, swipe-up home gesture,
 * notifications, brightness & screen power management.
 */
#include "os.h"
#include <math.h>
#include <string.h>
#include <time.h>
#include "display.h"
#include "pmu.h"
#include "audio.h"
#include "nvs.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static const char *TAG = "os";

#define MAX_APPS 9
#define ICON_SZ  120
#define ICON_R   32
#define GRID_Y   246
#define ZONE_H   42

/* ------------------------------------------------------------------ state */
static const os_app_t *s_apps[MAX_APPS];
static int s_app_cnt;
static lv_obj_t *s_icons[MAX_APPS];
static lv_obj_t *s_icon_names[MAX_APPS];
static lv_area_t s_icon_rect[MAX_APPS];

static lv_obj_t *s_home, *s_clock, *s_date, *s_status;
static lv_obj_t *s_zone, *s_pill, *s_notif;
static lv_timer_t *s_clock_timer, *s_power_timer;

static uint8_t s_bright = 80, s_vol = 70;
static int s_sleep_idx = 1;
static const uint32_t s_sleep_ms[] = {15000, 30000, 60000, 120000, 300000, 0};
static const char *s_sleep_lbl[] = {"15 s", "30 s", "1 min", "2 min", "5 min", "Jamais"};

static bool s_screen_on = true, s_panel_sleeping, s_dimmed, s_keep_awake, s_capture_btn;
static bool s_pill_wanted = true;
static bool s_swallow_btn[BTN_COUNT];
static int32_t s_cur_raw;

/* card (the window that morphs between the icon and the full-screen app) */
enum { F_X, F_Y, F_W, F_H, F_R, F_MIX, F_GLYPH, F_CONTENT, F_HOME, F_N };
typedef struct { float f[F_N]; } cstate_t;

static struct {
    const os_app_t *app;
    int idx;
    lv_obj_t *card, *glyph, *content;
    bool busy;
    bool dragging;
    lv_point_t start;
    lv_point_t hist_p[4];
    uint32_t hist_t[4];
    int hist_n;
} s_cur;
static cstate_t s_from, s_to, s_now;
static float s_win[F_N][2];

/* ------------------------------------------------------------------ helpers */
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

lv_obj_t *os_make_box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t *os_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text ? text : "");
    return l;
}

/* damped spring step response, t = normalised time 0..1 (z: damping, w: stiffness) */
static float spring_zw(float t, float z, float w)
{
    if (t >= 1.0f) return 1.0f;
    const float wd = w * sqrtf(1 - z * z);
    float e = expf(-z * w * t);
    return 1.0f - e * (cosf(wd * t) + (z * w / wd) * sinf(wd * t));
}

static float spring_curve(float t) { return spring_zw(t, 0.7f, 8.2f); }
static float geo_open(float t) { return spring_zw(t, 0.78f, 7.6f); }
static float geo_close(float t) { return spring_zw(t, 0.74f, 8.0f); }
static float geo_quart(float t) { t = 1 - t; return 1 - t * t * t * t; }
static float ease_io(float t) { return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2; }

static float anim_t(const lv_anim_t *a)
{
    return a->duration > 0 ? clampf((float)a->act_time / a->duration, 0, 1) : 1;
}

int32_t os_path_spring(const lv_anim_t *a)
{
    return a->start_value + (int32_t)lroundf((a->end_value - a->start_value) * spring_curve(anim_t(a)));
}

int32_t os_path_out_quart(const lv_anim_t *a)
{
    float t = 1 - anim_t(a);
    return a->start_value + (int32_t)lroundf((a->end_value - a->start_value) * (1 - t * t * t * t));
}

int32_t os_path_in_out(const lv_anim_t *a)
{
    float t = anim_t(a);
    float e = t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2;
    return a->start_value + (int32_t)lroundf((a->end_value - a->start_value) * e);
}

static void exec_opa(void *o, int32_t v) { lv_obj_set_style_opa(o, v, 0); }
static void exec_ty(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

static void anim_simple(void *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
                        uint32_t delay, lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path ? path : os_path_out_quart);
    if (done) lv_anim_set_completed_cb(&a, done);
    if (delay) exec(obj, from);
    lv_anim_start(&a);
}

/* ------------------------------------------------------------------ settings */
static void nvs_save_u8(const char *k, uint8_t v)
{
    nvs_handle_t h;
    if (nvs_open("aiio", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, k, v);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void settings_load(void)
{
    nvs_handle_t h;
    if (nvs_open("aiio", NVS_READONLY, &h) != ESP_OK) return;
    uint8_t v;
    if (nvs_get_u8(h, "bright", &v) == ESP_OK) s_bright = v;
    if (nvs_get_u8(h, "vol", &v) == ESP_OK) s_vol = v;
    if (nvs_get_u8(h, "sleep", &v) == ESP_OK && v < sizeof(s_sleep_ms) / 4) s_sleep_idx = v;
    nvs_close(h);
}

static uint8_t pct_to_raw(uint8_t pct)
{
    int v = (int)(powf(pct / 100.0f, 1.5f) * 255 + 0.5f);
    return v < 3 ? 3 : v > 255 ? 255 : v;
}

static void bright_exec(void *var, int32_t v)
{
    s_cur_raw = v;
    display_set_brightness_raw((uint8_t)v);
}

static void bright_anim(int32_t to, uint32_t ms, lv_anim_completed_cb_t done)
{
    lv_anim_delete(&s_cur_raw, bright_exec);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_cur_raw);
    lv_anim_set_exec_cb(&a, bright_exec);
    lv_anim_set_values(&a, s_cur_raw, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    if (done) lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

uint8_t os_get_brightness(void) { return s_bright; }
void os_set_brightness(uint8_t pct, bool save)
{
    s_bright = pct < 2 ? 2 : pct > 100 ? 100 : pct;
    if (s_screen_on && !s_dimmed) {
        lv_anim_delete(&s_cur_raw, bright_exec);
        bright_exec(NULL, pct_to_raw(s_bright));
    }
    if (save) nvs_save_u8("bright", s_bright);
}

uint8_t os_get_volume(void) { return s_vol; }
void os_set_volume(uint8_t v, bool save)
{
    s_vol = v > 100 ? 100 : v;
    audio_set_volume(s_vol);
    if (save) nvs_save_u8("vol", s_vol);
}

int os_get_sleep_idx(void) { return s_sleep_idx; }
int os_sleep_option_count(void) { return sizeof(s_sleep_ms) / sizeof(s_sleep_ms[0]); }
const char *os_sleep_label(int i) { return s_sleep_lbl[i % os_sleep_option_count()]; }
void os_set_sleep_idx(int idx)
{
    s_sleep_idx = idx % os_sleep_option_count();
    nvs_save_u8("sleep", s_sleep_idx);
}

void os_keep_awake(bool on) { s_keep_awake = on; lv_display_trigger_activity(NULL); }
void os_capture_buttons(bool on) { s_capture_btn = on; }
bool os_app_is_open(void) { return s_cur.app != NULL; }

/* ------------------------------------------------------------------ power */
static void pm_light_sleep(bool en)
{
    esp_pm_config_t c = {.max_freq_mhz = 160, .min_freq_mhz = 40, .light_sleep_enable = en};
    esp_err_t e = esp_pm_configure(&c);
    if (e != ESP_OK) ESP_LOGW(TAG, "pm configure: %s", esp_err_to_name(e));
}

/* pause the input polling timers while the screen is off so the CPU can sleep */
static void indev_timers(bool run)
{
    for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i)) {
        lv_timer_t *t = lv_indev_get_read_timer(i);
        if (!t) continue;
        if (run) lv_timer_resume(t);
        else lv_timer_pause(t);
    }
}

static void off_done(lv_anim_t *a)
{
    if (s_screen_on) return;
    display_panel_sleep(true);
    s_panel_sleeping = true;
    lv_display_enable_invalidation(display_get(), false);
    indev_timers(false);
    lv_timer_pause(s_clock_timer);
    lv_timer_pause(s_power_timer);
    display_touch_wake_mode(true);
    pm_light_sleep(true);
    ESP_LOGI(TAG, "screen off");
}

void os_screen_off(void)
{
    if (!s_screen_on) return;
    s_screen_on = false;
    s_dimmed = false;
    bright_anim(0, 260, off_done);
}

static void update_clock(bool force);

static volatile bool s_wake_req;

/* may be called from any task: the actual wake-up (which renders) runs in the UI task */
void os_screen_on(void)
{
    s_wake_req = true;
    ui_wake();
}

static void screen_on_now(void)
{
    if (s_screen_on) return;
    s_screen_on = true;
    lv_anim_delete(&s_cur_raw, bright_exec);
    if (s_panel_sleeping) {
        pm_light_sleep(false);
        display_touch_wake_mode(false);
        display_panel_sleep(false);
        s_panel_sleeping = false;
        lv_display_enable_invalidation(display_get(), true);
        update_clock(true);
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_layer_top());
        lv_obj_invalidate(lv_layer_sys());
        lv_timer_resume(s_clock_timer);
        lv_timer_resume(s_power_timer);
        indev_timers(true);
        if (display_touch_indev()) lv_indev_wait_release(display_touch_indev());
        lv_refr_now(display_get());
        ESP_LOGI(TAG, "screen on");
    }
    lv_display_trigger_activity(NULL);
    bright_anim(pct_to_raw(s_bright), 320, NULL);
}

/* called by the UI task before each LVGL round: tap-to-wake */
typedef struct { uint8_t id, ev; uint32_t held; } btn_msg_t;
static QueueHandle_t s_btn_q;
static void handle_button(btn_id_t id, btn_ev_t ev, uint32_t held);

static void ui_pre_hook(void)
{
    if (s_wake_req || (s_panel_sleeping && display_touch_irq_pending())) {
        s_wake_req = false;
        screen_on_now();
    }
    btn_msg_t m;
    while (s_btn_q && xQueueReceive(s_btn_q, &m, 0) == pdTRUE) handle_button(m.id, m.ev, m.held);
}

static void power_tick(lv_timer_t *t)
{
    if (!s_screen_on) return;
    audio_status_t as;
    audio_get_status(&as);
    uint32_t lim = s_sleep_ms[s_sleep_idx];
    uint32_t idle = lv_display_get_inactive_time(NULL);
    bool busy = s_keep_awake || as.state != AUDIO_IDLE;
    if (!lim || busy) {
        if (s_dimmed) { s_dimmed = false; bright_anim(pct_to_raw(s_bright), 200, NULL); }
        return;
    }
    if (idle >= lim) {
        os_screen_off();
    } else if (idle + 5000 >= lim && !s_dimmed) {
        s_dimmed = true;
        int32_t d = pct_to_raw(s_bright) / 4;
        bright_anim(d < 3 ? 3 : d, 500, NULL);
    } else if (s_dimmed && idle + 5000 < lim) {
        s_dimmed = false;
        bright_anim(pct_to_raw(s_bright), 200, NULL);
    }
}

/* ------------------------------------------------------------------ launcher */
static const char *s_days[] = {"dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"};
static const char *s_months[] = {"janvier", "février", "mars", "avril", "mai", "juin", "juillet",
                                 "août", "septembre", "octobre", "novembre", "décembre"};

static void update_status(void)
{
    pmu_status_t st;
    pmu_get_status(&st);
    char buf[48];
    if (st.percent >= 0) {
        const char *ic = st.percent > 85 ? ICON_BAT_FULL : st.percent > 60 ? ICON_BAT_3 : st.percent > 35 ? ICON_BAT_2
                       : st.percent > 12 ? ICON_BAT_1 : ICON_BAT_EMPTY;
        snprintf(buf, sizeof(buf), "%s%s  %d %%", st.charging ? ICON_BOLT " " : "", ic, st.percent);
    } else {
        snprintf(buf, sizeof(buf), ICON_BOLT "  USB");
    }
    lv_label_set_text(s_status, buf);
}

static void update_clock(bool force)
{
    static int last_min = -1, tick;
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    if (force || t.tm_min != last_min) {
        last_min = t.tm_min;
        lv_label_set_text_fmt(s_clock, "%02d:%02d", t.tm_hour, t.tm_min);
        lv_label_set_text_fmt(s_date, "%s %d %s", s_days[t.tm_wday], t.tm_mday, s_months[t.tm_mon]);
    }
    if (force || ++tick % 20 == 0) update_status();
}

static void clock_tick(lv_timer_t *t) { update_clock(false); }

/* ------------------------------------------------------------------ card animation */
static void card_apply(const cstate_t *s)
{
    s_now = *s;
    lv_obj_t *c = s_cur.card;
    int w = lroundf(s->f[F_W]), h = lroundf(s->f[F_H]);
    lv_obj_set_pos(c, lroundf(s->f[F_X]), lroundf(s->f[F_Y]));
    lv_obj_set_size(c, w < 2 ? 2 : w, h < 2 ? 2 : h);
    lv_obj_set_style_radius(c, lroundf(clampf(s->f[F_R], 0, 200)), 0);
    uint8_t m = (uint8_t)clampf(s->f[F_MIX], 0, 255);
    lv_obj_set_style_bg_color(c, lv_color_mix(C_BG, lv_color_hex(s_cur.app->color_top), m), 0);
    lv_obj_set_style_bg_grad_color(c, lv_color_mix(C_BG, lv_color_hex(s_cur.app->color_bottom), m), 0);
    lv_obj_set_style_opa(s_cur.glyph, (lv_opa_t)clampf(s->f[F_GLYPH], 0, 255), 0);
    if (s_cur.content) {
        /* the app stays centred in the morphing window: a "reveal" through the growing card */
        lv_obj_set_pos(s_cur.content, (w - SCREEN_W) / 2, (h - SCREEN_H) / 2);
        lv_obj_set_style_opa(s_cur.content, (lv_opa_t)clampf(s->f[F_CONTENT], 0, 255), 0);
    }
    lv_obj_set_style_opa(s_home, (lv_opa_t)clampf(s->f[F_HOME], 0, 255), 0);
}

static float (*s_geo)(float);

/* v = linear time 0..1024. Geometry follows a spring (may overshoot), the other
   properties ease within their own time window. */
static void tween_exec(void *var, int32_t v)
{
    float t = v / 1024.0f;
    float g = s_geo ? s_geo(t) : t;
    cstate_t st;
    for (int i = 0; i < F_N; i++) {
        float q;
        if (i <= F_H) q = g;
        else q = ease_io(clampf((t - s_win[i][0]) / (s_win[i][1] - s_win[i][0]), 0, 1));
        st.f[i] = s_from.f[i] + (s_to.f[i] - s_from.f[i]) * q;
    }
    card_apply(&st);
}

static void set_win(int f, float a, float b) { s_win[f][0] = a; s_win[f][1] = b; }
static void reset_win(void) { for (int i = 0; i < F_N; i++) set_win(i, 0, 1); }

static void tween_start(uint32_t ms, float (*geo)(float), lv_anim_completed_cb_t done)
{
    s_geo = geo;
    lv_anim_delete(&s_cur, tween_exec);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_cur);
    lv_anim_set_exec_cb(&a, tween_exec);
    lv_anim_set_values(&a, 0, 1024);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

static void state_icon(cstate_t *s, int idx)
{
    const lv_area_t *r = &s_icon_rect[idx];
    s->f[F_X] = r->x1; s->f[F_Y] = r->y1;
    s->f[F_W] = lv_area_get_width(r); s->f[F_H] = lv_area_get_height(r);
    s->f[F_R] = ICON_R; s->f[F_MIX] = 0; s->f[F_GLYPH] = 255; s->f[F_CONTENT] = 0; s->f[F_HOME] = 255;
}

static void state_full(cstate_t *s)
{
    s->f[F_X] = 0; s->f[F_Y] = 0; s->f[F_W] = SCREEN_W; s->f[F_H] = SCREEN_H;
    s->f[F_R] = 0; s->f[F_MIX] = 255; s->f[F_GLYPH] = 0; s->f[F_CONTENT] = 255; s->f[F_HOME] = 0;
}

static void pill_show(bool show)
{
    lv_anim_delete(s_pill, exec_opa);
    if (show && s_pill_wanted) {
        lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
        anim_simple(s_pill, exec_opa, 0, 255, 400, 0, NULL, NULL);
    } else {
        lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    }
}

void os_set_home_indicator(bool visible)
{
    /* hiding the indicator also disables the swipe-up gesture (full-screen tests) */
    s_pill_wanted = visible;
    if (!s_cur.app || !s_cur.content || s_cur.dragging) return;
    if (visible) {
        lv_obj_remove_flag(s_zone, LV_OBJ_FLAG_HIDDEN);
        pill_show(true);
    } else {
        lv_obj_add_flag(s_zone, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    }
}

static void open_done(lv_anim_t *a)
{
    lv_obj_add_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    s_cur.busy = false;
    if (s_pill_wanted) lv_obj_remove_flag(s_zone, LV_OBJ_FLAG_HIDDEN);
    pill_show(true);
}

static void open_app(int idx)
{
    if (s_cur.app || idx < 0 || idx >= s_app_cnt) return;
    lv_display_trigger_activity(NULL);
    s_cur.app = s_apps[idx];
    s_cur.idx = idx;
    s_cur.busy = true;
    s_pill_wanted = true;

    lv_obj_t *card = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    s_cur.card = card;
    s_cur.glyph = s_cur.app->icon_create ? s_cur.app->icon_create(card)
                                         : os_label(card, &font_icon, C_TEXT, s_cur.app->icon);
    lv_obj_center(s_cur.glyph);

    /* build the app now (before the motion starts, so no hitch mid-animation);
       it fades in while the card reaches the screen edges */
    lv_obj_t *c = os_make_box(card);
    lv_obj_set_size(c, SCREEN_W, SCREEN_H);
    lv_obj_set_style_opa(c, 0, 0);
    s_cur.content = c;
    if (s_cur.app->create) s_cur.app->create(c);

    /* start from the icon exactly where it is (it may be shrunk by the press) */
    state_icon(&s_from, idx);
    lv_area_t now;
    lv_obj_get_coords(s_icons[idx], &now);
    s_from.f[F_X] = now.x1; s_from.f[F_Y] = now.y1;
    s_from.f[F_W] = lv_area_get_width(&now); s_from.f[F_H] = lv_area_get_height(&now);
    state_full(&s_to);
    reset_win();
    set_win(F_CONTENT, 0.4f, 0.85f);
    set_win(F_R, 0.05f, 0.6f);
    set_win(F_MIX, 0.12f, 0.6f);
    set_win(F_GLYPH, 0.0f, 0.32f);
    set_win(F_HOME, 0.0f, 0.45f);
    card_apply(&s_from);
    lv_obj_set_style_opa(s_icons[idx], 0, 0);
    lv_obj_set_size(s_icons[idx], ICON_SZ, ICON_SZ);
    lv_obj_set_pos(s_icons[idx], s_icon_rect[idx].x1, s_icon_rect[idx].y1);
    tween_start(640, geo_open, open_done);
}

static void close_done(lv_anim_t *a)
{
    lv_obj_delete(s_cur.card);
    lv_obj_set_style_opa(s_icons[s_cur.idx], 255, 0);
    lv_obj_set_style_opa(s_home, 255, 0);
    memset(&s_cur, 0, sizeof(s_cur));
}

static void close_app(void)
{
    if (!s_cur.app) return;
    lv_display_trigger_activity(NULL);
    s_cur.busy = true;
    s_cur.dragging = false;
    if (s_cur.content) {
        lv_anim_delete(s_cur.content, NULL);
        if (s_cur.app->destroy) s_cur.app->destroy();
        lv_obj_delete(s_cur.content);
        s_cur.content = NULL;
    }
    s_capture_btn = false;
    s_keep_awake = false;
    lv_obj_add_flag(s_zone, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_home, LV_OBJ_FLAG_HIDDEN);

    s_from = s_now;
    s_from.f[F_CONTENT] = 0;
    state_icon(&s_to, s_cur.idx);
    reset_win();
    set_win(F_R, 0, 0.4f);
    set_win(F_MIX, 0, 0.42f);
    set_win(F_GLYPH, 0.15f, 0.5f);
    set_win(F_HOME, 0, 0.5f);
    tween_start(600, geo_close, close_done);
}

void os_go_home(void)
{
    if (s_cur.app && !s_cur.busy) close_app();
}

static void springback_done(lv_anim_t *a)
{
    lv_obj_add_flag(s_home, LV_OBJ_FLAG_HIDDEN);
    s_cur.busy = false;
    pill_show(true);
}

static void drag_apply(lv_point_t p)
{
    float dy = s_cur.start.y - p.y;
    if (dy < 0) dy = 0;
    float k = clampf(dy / 340.0f, 0, 1.25f);
    float s = 1.0f - 0.58f * clampf(k, 0, 1) - 0.1f * clampf(k - 1, 0, 0.25f);
    float w = SCREEN_W * s;
    float cx = SCREEN_W / 2 + (p.x - s_cur.start.x) * 0.7f;
    float bottom = SCREEN_H - dy * 0.8f;
    cstate_t st;
    st.f[F_W] = w;
    st.f[F_H] = w;
    st.f[F_X] = cx - w / 2;
    st.f[F_Y] = bottom - w;
    st.f[F_R] = clampf(dy * 0.35f, 0, 48);
    st.f[F_MIX] = 255 * (1 - clampf((k - 0.04f) / 0.36f, 0, 1));
    st.f[F_GLYPH] = 255 * clampf((k - 0.12f) / 0.3f, 0, 1);
    st.f[F_CONTENT] = 255 * (1 - clampf(k / 0.22f, 0, 1));
    st.f[F_HOME] = 255 * clampf(k / 0.5f, 0, 1);
    card_apply(&st);
}

static void zone_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (!s_cur.app || (s_cur.busy && !s_cur.dragging)) return;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    uint32_t now = lv_tick_get();

    if (code == LV_EVENT_PRESSED) {
        s_cur.start = p;
        s_cur.dragging = false;
        s_cur.hist_n = 0;
    } else if (code == LV_EVENT_PRESSING) {
        int i = s_cur.hist_n++ % 4;
        s_cur.hist_p[i] = p;
        s_cur.hist_t[i] = now;
        int dy = s_cur.start.y - p.y;
        if (!s_cur.dragging) {
            if (dy < 12) return;
            s_cur.dragging = true;
            s_cur.busy = true;
            lv_anim_delete(&s_cur, tween_exec);
            lv_obj_remove_flag(s_home, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
        }
        drag_apply(p);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!s_cur.dragging) return;
        s_cur.dragging = false;
        int dy = s_cur.start.y - p.y;
        /* velocity over the last few samples, px/ms upwards */
        float vy = 0;
        if (s_cur.hist_n >= 2) {
            int last = (s_cur.hist_n - 1) % 4;
            int first = s_cur.hist_n >= 4 ? s_cur.hist_n % 4 : 0;
            uint32_t dt = s_cur.hist_t[last] - s_cur.hist_t[first];
            if (dt > 0) vy = (float)(s_cur.hist_p[first].y - s_cur.hist_p[last].y) / dt;
        }
        if (dy > 130 || (vy > 0.45f && dy > 30)) {
            close_app();
        } else {
            s_from = s_now;
            state_full(&s_to);
            reset_win();
            set_win(F_HOME, 0, 0.5f);
            tween_start(340, geo_quart, springback_done);
        }
    }
}

/* ------------------------------------------------------------------ icons */
static void icon_size_exec(void *obj, int32_t v)
{
    int idx = (int)(intptr_t)lv_obj_get_user_data(obj);
    const lv_area_t *r = &s_icon_rect[idx];
    int cx = (r->x1 + r->x2 + 1) / 2, cy = (r->y1 + r->y2 + 1) / 2;
    lv_obj_set_size(obj, v, v);
    lv_obj_set_pos(obj, cx - v / 2, cy - v / 2);
    lv_obj_set_style_radius(obj, v * ICON_R / ICON_SZ, 0);
}

static void icon_event(lv_event_t *e)
{
    lv_obj_t *ic = lv_event_get_target(e);
    int idx = (int)(intptr_t)lv_obj_get_user_data(ic);
    int cur = lv_obj_get_width(ic);
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_cur.app) return;
        lv_anim_delete(ic, icon_size_exec);
        anim_simple(ic, icon_size_exec, cur, ICON_SZ * 88 / 100, 110, 0, os_path_out_quart, NULL);
        break;
    case LV_EVENT_PRESS_LOST:
        lv_anim_delete(ic, icon_size_exec);
        anim_simple(ic, icon_size_exec, cur, ICON_SZ, 380, 0, os_path_spring, NULL);
        break;
    case LV_EVENT_CLICKED:
        lv_anim_delete(ic, icon_size_exec);
        open_app(idx);
        break;
    default:
        break;
    }
}

void os_register_app(const os_app_t *app)
{
    if (s_app_cnt < MAX_APPS) s_apps[s_app_cnt++] = app;
}

static void build_launcher(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    s_home = os_make_box(scr);
    lv_obj_set_size(s_home, SCREEN_W, SCREEN_H);

    s_status = os_label(s_home, &font_s, C_TEXT2, "");
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 12);
    s_clock = os_label(s_home, &font_clock, C_TEXT, "00:00");
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 66);
    s_date = os_label(s_home, &font_s, C_TEXT2, "");
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 186);

    int cols = s_app_cnt < 3 ? s_app_cnt : 3;
    int gap = 34;
    int x0 = (SCREEN_W - (cols * ICON_SZ + (cols - 1) * gap)) / 2;
    for (int i = 0; i < s_app_cnt; i++) {
        const os_app_t *app = s_apps[i];
        int col = i % 3, row = i / 3;
        int x = x0 + col * (ICON_SZ + gap), y = GRID_Y + row * (ICON_SZ + 56);
        lv_area_set(&s_icon_rect[i], x, y, x + ICON_SZ - 1, y + ICON_SZ - 1);

        lv_obj_t *ic = lv_obj_create(s_home);
        lv_obj_remove_style_all(ic);
        lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(ic, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(ic, x, y);
        lv_obj_set_size(ic, ICON_SZ, ICON_SZ);
        lv_obj_set_style_radius(ic, ICON_R, 0);
        lv_obj_set_style_bg_opa(ic, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(ic, lv_color_hex(app->color_top), 0);
        lv_obj_set_style_bg_grad_color(ic, lv_color_hex(app->color_bottom), 0);
        lv_obj_set_style_bg_grad_dir(ic, LV_GRAD_DIR_VER, 0);
        lv_obj_set_user_data(ic, (void *)(intptr_t)i);
        lv_obj_add_event_cb(ic, icon_event, LV_EVENT_ALL, NULL);
        lv_obj_t *g = app->icon_create ? app->icon_create(ic) : os_label(ic, &font_icon, C_TEXT, app->icon);
        lv_obj_center(g);
        s_icons[i] = ic;

        lv_obj_t *n = os_label(s_home, &font_s, C_TEXT, app->name);
        lv_obj_set_width(n, ICON_SZ + gap);
        lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(n, x - gap / 2, y + ICON_SZ + 12);
        s_icon_names[i] = n;
    }

    /* swipe-up zone + home indicator (top layer, only while an app is open) */
    s_zone = os_make_box(lv_layer_top());
    lv_obj_set_size(s_zone, SCREEN_W, ZONE_H);
    lv_obj_align(s_zone, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(s_zone, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_zone, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_zone, zone_event, LV_EVENT_ALL, NULL);

    s_pill = os_make_box(lv_layer_top());
    lv_obj_set_size(s_pill, 150, 8);
    lv_obj_align(s_pill, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_set_style_radius(s_pill, 4, 0);
    lv_obj_set_style_bg_opa(s_pill, 200, 0);
    lv_obj_set_style_bg_color(s_pill, lv_color_hex(0xE5E5EA), 0);
    lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
}

static void icon_pop_exec(void *obj, int32_t v) { icon_size_exec(obj, v); }

static void boot_animation(void)
{
    anim_simple(s_clock, exec_ty, 46, 0, 900, 120, os_path_out_quart, NULL);
    anim_simple(s_clock, exec_opa, 0, 255, 700, 120, os_path_out_quart, NULL);
    anim_simple(s_date, exec_ty, 30, 0, 900, 260, os_path_out_quart, NULL);
    anim_simple(s_date, exec_opa, 0, 255, 700, 260, os_path_out_quart, NULL);
    anim_simple(s_status, exec_opa, 0, 255, 700, 420, os_path_out_quart, NULL);
    for (int i = 0; i < s_app_cnt; i++) {
        anim_simple(s_icons[i], icon_pop_exec, 0, ICON_SZ, 700, 420 + i * 80, os_path_spring, NULL);
        anim_simple(s_icon_names[i], exec_opa, 0, 255, 500, 600 + i * 80, os_path_out_quart, NULL);
        anim_simple(s_icon_names[i], exec_ty, 16, 0, 600, 600 + i * 80, os_path_out_quart, NULL);
    }
}

/* ------------------------------------------------------------------ notifications */
static void notif_exec_y(void *o, int32_t v) { lv_obj_set_y(o, v); }
static void notif_deleted(lv_anim_t *a) { lv_obj_delete(a->var); }

static void notif_hide(lv_obj_t *n)
{
    lv_anim_delete(n, notif_exec_y);
    if (n == s_notif) s_notif = NULL;
    lv_obj_remove_flag(n, LV_OBJ_FLAG_CLICKABLE);
    anim_simple(n, notif_exec_y, lv_obj_get_y(n), -130, 300, 0, lv_anim_path_ease_in, notif_deleted);
}

static void notif_timer(lv_timer_t *t)
{
    lv_obj_t *n = lv_timer_get_user_data(t);
    if (n == s_notif) notif_hide(n);
}

static void notif_click(lv_event_t *e) { notif_hide(lv_event_get_target(e)); }

void os_notify(const char *icon, const char *text, lv_color_t color)
{
    if (s_notif) notif_hide(s_notif);
    lv_display_trigger_activity(NULL);
    if (!s_screen_on) screen_on_now();

    lv_obj_t *n = os_make_box(lv_layer_sys());
    lv_obj_set_size(n, 432, 92);
    lv_obj_set_pos(n, (SCREEN_W - 432) / 2, -130);
    lv_obj_set_style_radius(n, 46, 0);
    lv_obj_set_style_bg_opa(n, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(n, lv_color_hex(0x1F1F23), 0);
    lv_obj_set_style_border_width(n, 2, 0);
    lv_obj_set_style_border_color(n, lv_color_hex(0x34343A), 0);
    lv_obj_add_flag(n, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(n, notif_click, LV_EVENT_CLICKED, NULL);

    lv_obj_t *dot = os_make_box(n);
    lv_obj_set_size(dot, 64, 64);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dot, color, 0);
    lv_obj_t *gl = os_label(dot, &font_m, C_TEXT, icon ? icon : ICON_INFO);
    lv_obj_center(gl);

    lv_obj_t *l = os_label(n, &font_m, C_TEXT, text);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, 320);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 94, 0);

    s_notif = n;
    anim_simple(n, notif_exec_y, -130, 22, 620, 0, os_path_spring, NULL);
    lv_timer_t *t = lv_timer_create(notif_timer, 2600, n);
    lv_timer_set_repeat_count(t, 1);
}

/* ------------------------------------------------------------------ buttons */
/* button task -> UI task (bigger stack, LVGL context) */
static void on_button(btn_id_t id, btn_ev_t ev, uint32_t held)
{
    btn_msg_t m = {id, ev, held};
    if (s_btn_q) xQueueSend(s_btn_q, &m, 0);
    ui_wake();
}

static void handle_button(btn_id_t id, btn_ev_t ev, uint32_t held)
{
    lv_display_trigger_activity(NULL);
    if (!s_screen_on || s_panel_sleeping) {
        if (ev == BTN_EV_DOWN) {
            s_swallow_btn[id] = true;
            os_screen_on();
        }
        return;
    }
    if (s_swallow_btn[id]) {
        if (ev == BTN_EV_UP) s_swallow_btn[id] = false;
        return;
    }
    if (s_cur.app && s_cur.app->on_button && !s_cur.busy && s_cur.app->on_button(id, ev, held)) return;
    if (s_capture_btn) return;
    if (ev == BTN_EV_CLICK) {
        if (id == BTN_PWR) os_screen_off();
        else if (id == BTN_KEY) os_go_home();
    }
}

/* ------------------------------------------------------------------ start */
void os_start(void)
{
    settings_load();
    audio_set_volume(s_vol);
    pm_light_sleep(false);

    ui_lock(-1);
    display_set_pre_hook(ui_pre_hook);
    build_launcher();
    update_clock(true);
    s_clock_timer = lv_timer_create(clock_tick, 1000, NULL);
    s_power_timer = lv_timer_create(power_tick, 250, NULL);

    /* first frame with everything hidden, then fade the panel in */
    lv_obj_set_style_opa(s_clock, 0, 0);
    lv_obj_set_style_opa(s_date, 0, 0);
    lv_obj_set_style_opa(s_status, 0, 0);
    for (int i = 0; i < s_app_cnt; i++) {
        icon_size_exec(s_icons[i], 0);
        lv_obj_set_style_opa(s_icon_names[i], 0, 0);
    }
    lv_refr_now(display_get());
    s_cur_raw = 0;
    bright_anim(pct_to_raw(s_bright), 600, NULL);
    boot_animation();
    ui_unlock();

    s_btn_q = xQueueCreate(16, sizeof(btn_msg_t));
    buttons_init(on_button);
    ESP_LOGI(TAG, "aiio OS started, %d app(s)", s_app_cnt);
}
