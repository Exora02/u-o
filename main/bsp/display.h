#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

esp_err_t display_init(void);        /* panel + touch + LVGL + UI task */
void display_start(void);            /* start the LVGL task */
bool display_running(void);          /* true once the LVGL task exists */

bool ui_lock(int timeout_ms);        /* -1 = wait forever */
void ui_unlock(void);
void ui_wake(void);                  /* wake the UI task early (from any task) */
void ui_wake_from_isr(void);

lv_display_t *display_get(void);
lv_indev_t *display_touch_indev(void);

/* Panel controls: call with the UI lock held (or from LVGL callbacks) */
void display_set_brightness_raw(uint8_t v255);
void display_panel_sleep(bool sleep);

/* Touch helpers */
bool display_touch_irq_pending(void);
void display_touch_wake_mode(bool enable);

/* Called by the UI task (lock held) before every LVGL round */
void display_set_pre_hook(void (*hook)(void));

uint32_t display_frame_count(void);  /* rendered frames since boot */

/* Run fn(arg) in the UI task (lock held) and wait for it: for LVGL work from small-stack tasks */
void display_run_in_ui(void (*fn)(void *), void *arg);

/* Screen capture hook (debug/remote.c) */
typedef void (*display_capture_cb_t)(const lv_area_t *area, const uint8_t *px);
void display_set_capture_cb(display_capture_cb_t cb);
