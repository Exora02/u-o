#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "buttons.h"
#include "theme.h"

typedef struct {
    const char *name;
    const char *icon;          /* glyph from fonts.h (rendered with font_icon) */
    uint32_t color_top;        /* icon gradient */
    uint32_t color_bottom;
    void (*create)(lv_obj_t *root);   /* build the UI inside a 480x480 black root */
    void (*destroy)(void);            /* stop timers/tasks; the root is deleted by the OS */
    /* optional: return true to consume a button event */
    bool (*on_button)(btn_id_t id, btn_ev_t ev, uint32_t held_ms);
    /* optional: build the icon content instead of the `icon` glyph (centred by the OS) */
    lv_obj_t *(*icon_create)(lv_obj_t *parent);
} os_app_t;

void os_register_app(const os_app_t *app);
void os_start(void);                 /* builds the launcher and plays the boot animation */

/* Navigation */
void os_go_home(void);               /* animated close of the current app */
bool os_app_is_open(void);

/* System UI */
void os_notify(const char *icon, const char *text, lv_color_t color);
void os_set_home_indicator(bool visible);
void os_keep_awake(bool on);         /* block auto screen-off (recording, tests...) */
void os_capture_buttons(bool on);    /* buttons go only to the app (button test) */

/* Settings (persisted in NVS) */
uint8_t os_get_brightness(void);
void os_set_brightness(uint8_t pct, bool save);
uint8_t os_get_volume(void);
void os_set_volume(uint8_t vol, bool save);
int os_get_sleep_idx(void);
void os_set_sleep_idx(int idx);
int os_sleep_option_count(void);
const char *os_sleep_label(int idx);

/* Power */
void os_screen_off(void);
void os_screen_on(void);

/* Easing helpers shared with apps (lv_anim path callbacks) */
int32_t os_path_spring(const lv_anim_t *a);
int32_t os_path_out_quart(const lv_anim_t *a);
int32_t os_path_in_out(const lv_anim_t *a);

/* Small UI helpers */
lv_obj_t *os_make_box(lv_obj_t *parent);  /* style-less container */
lv_obj_t *os_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text);
