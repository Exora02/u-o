/* Settings app: shared page/navigation helpers (internal) */
#pragma once
#include "os.h"

extern const os_app_t app_settings;

typedef bool (*st_btn_cb_t)(btn_id_t id, btn_ev_t ev, uint32_t held_ms);

/* Push a page sliding in from the right. title == NULL -> full-screen page
   without header. Returns the container to fill (480 wide). */
lv_obj_t *st_page_push(const char *title, void (*on_close)(void));
void st_page_pop(void);
void st_page_set_buttons(st_btn_cb_t cb);   /* buttons for the top page */

/* Building blocks */
lv_obj_t *st_list(lv_obj_t *content);                      /* scrolling column */
lv_obj_t *st_group(lv_obj_t *list, const char *title);     /* rounded card with caption */
lv_obj_t *st_row(lv_obj_t *group, const char *icon, uint32_t color, const char *text,
                 const char *value, lv_event_cb_t cb, void *user);
lv_obj_t *st_row_value(lv_obj_t *row);                     /* the right-hand value label */
lv_obj_t *st_slider_row(lv_obj_t *group, const char *icon_lo, const char *icon_hi, int value,
                        lv_event_cb_t cb);
lv_obj_t *st_button(lv_obj_t *parent, const char *icon, const char *text, uint32_t color, int w,
                    lv_event_cb_t cb);
void st_button_set(lv_obj_t *btn, const char *icon, const char *text);
lv_obj_t *st_kv(lv_obj_t *group, const char *key, const char *value);  /* returns value label */
void st_pop_anim(lv_obj_t *obj);                           /* small "bump" scale feedback */

/* Pages */
void page_screen_test(void);
void page_touch_test(void);
void page_audio(void);
void page_buttons(void);
void page_gyro(void);
void page_sd(void);
void page_datetime(void);
void page_about(void);
