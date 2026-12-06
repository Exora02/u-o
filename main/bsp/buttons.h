#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Physical order on the top edge (seen from the screen): 1 BOOT, 2 PWR, 3 KEY */
typedef enum { BTN_BOOT = 0, BTN_PWR = 1, BTN_KEY = 2, BTN_COUNT } btn_id_t;
typedef enum { BTN_EV_DOWN, BTN_EV_UP, BTN_EV_CLICK, BTN_EV_LONG } btn_ev_t;

/* Called from the button task (keep it short: forward to the UI task) */
typedef void (*btn_cb_t)(btn_id_t id, btn_ev_t ev, uint32_t held_ms);

void buttons_init(btn_cb_t cb);
bool buttons_is_down(btn_id_t id);
uint32_t buttons_held_ms(btn_id_t id);
const char *buttons_name(btn_id_t id);

/* debug: simulate a button state */
void buttons_inject(btn_id_t id, bool down);
