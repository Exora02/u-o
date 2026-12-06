/*
 * Remote control over the USB serial port (used by tools/remote.py):
 *   tap X Y | swipe X1 Y1 X2 Y2 [MS] | down X Y | move X Y | up
 *   btn N [MS] (N = 1..3) | combo N M MS | shot [SCALE] | mem | home | wake
 *   cc ...  (Claude companion link, see apps/claude_link.h)
 * Screenshots are streamed as "@S w h", "@R y <base64 rgb565le>"..., "@E".
 */
#include "remote.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "display.h"
#include "buttons.h"
#include "os.h"
#include "claude_link.h"

static lv_indev_t *s_vp;
static volatile bool s_vp_down;
static volatile int16_t s_vp_x, s_vp_y;
static int s_shot_scale;
static bool s_shot_ok;

static void out(const char *s, size_t n)
{
    if (!s_shot_ok) return;
    while (n) {
        int w = usb_serial_jtag_write_bytes(s, n, pdMS_TO_TICKS(500));
        if (w <= 0) { s_shot_ok = false; return; }
        s += w;
        n -= w;
    }
}

static void vp_read(lv_indev_t *indev, lv_indev_data_t *d)
{
    d->point.x = s_vp_x;
    d->point.y = s_vp_y;
    d->state = s_vp_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void vp_set(int x, int y, bool down)
{
    ui_lock(-1);
    if (!s_vp) {
        s_vp = lv_indev_create();
        lv_indev_set_type(s_vp, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(s_vp, vp_read);
        lv_indev_set_display(s_vp, display_get());
    }
    if (down) lv_display_trigger_activity(NULL);
    ui_unlock();
    s_vp_x = x;
    s_vp_y = y;
    s_vp_down = down;
    ui_wake();
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t remote_b64(char *dst, const uint8_t *src, size_t n)
{
    char *p = dst;
    size_t i = 0;
    for (; i + 2 < n; i += 3) {
        uint32_t v = src[i] << 16 | src[i + 1] << 8 | src[i + 2];
        *p++ = B64[v >> 18];
        *p++ = B64[(v >> 12) & 63];
        *p++ = B64[(v >> 6) & 63];
        *p++ = B64[v & 63];
    }
    if (i < n) {
        uint32_t v = src[i] << 16 | (i + 1 < n ? src[i + 1] << 8 : 0);
        *p++ = B64[v >> 18];
        *p++ = B64[(v >> 12) & 63];
        *p++ = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        *p++ = '=';
    }
    return p - dst;
}

/* called from flush_cb (UI task) with native RGB565 pixels */
static void capture(const lv_area_t *a, const uint8_t *px)
{
    static uint8_t row[480 * 2];
    static char line[480 * 3 + 32];
    int w = lv_area_get_width(a), sc = s_shot_scale;
    const uint16_t *p = (const uint16_t *)px;
    for (int y = a->y1; y <= a->y2; y++) {
        const uint16_t *r = p + (y - a->y1) * w;
        if ((y % sc) != 0) continue;
        int n = 0;
        for (int x = a->x1; x <= a->x2; x++) {
            if (x % sc) continue;
            uint16_t c = r[x - a->x1];
            row[n++] = c & 0xFF;
            row[n++] = c >> 8;
        }
        int l = sprintf(line, "@R %d %d ", (int)(y / sc), (int)((a->x1 + sc - 1) / sc));
        l += remote_b64(line + l, row, n);
        line[l++] = '\n';
        out(line, l);
    }
}

static void shot_in_ui(void *arg)
{
    lv_display_t *d = display_get();
    display_set_capture_cb(capture);
    lv_obj_invalidate(lv_display_get_screen_active(d));   /* full-screen area */
    lv_refr_now(d);
    display_set_capture_cb(NULL);
}

static void screenshot(int scale)
{
    if (scale < 1) scale = 1;
    if (scale > 4) scale = 4;
    char hdr[32];
    s_shot_scale = scale;
    s_shot_ok = true;
    int n = sprintf(hdr, "\n@S %d %d\n", 480 / scale, 480 / scale);
    out(hdr, n);
    display_run_in_ui(shot_in_ui, NULL);
    out("@E\n", 3);
}

static void swipe(int x1, int y1, int x2, int y2, int ms)
{
    int steps = ms / 16;
    if (steps < 2) steps = 2;
    vp_set(x1, y1, true);
    vTaskDelay(pdMS_TO_TICKS(40));
    for (int i = 1; i <= steps; i++) {
        vp_set(x1 + (x2 - x1) * i / steps, y1 + (y2 - y1) * i / steps, true);
        vTaskDelay(pdMS_TO_TICKS(16));
    }
    vTaskDelay(pdMS_TO_TICKS(30));
    vp_set(x2, y2, false);
}

static void wake_screen(void)
{
    os_screen_on();   /* asynchronous request */
    vTaskDelay(pdMS_TO_TICKS(150));
}

static void home_in_ui(void *arg) { os_go_home(); }

static void handle(char *l)
{
    int a, b, c, d;
    if (!strncmp(l, "cc ", 3)) {
        claude_link_rx(l + 3);   /* PC bridge for the Claude app: no ack, it streams */
        return;
    }
    if (sscanf(l, "tap %d %d", &a, &b) == 2) {
        wake_screen();
        vp_set(a, b, true);
        vTaskDelay(pdMS_TO_TICKS(90));
        vp_set(a, b, false);
    } else if (sscanf(l, "swipe %d %d %d %d", &a, &b, &c, &d) == 4) {
        int ms = 300;
        wake_screen();
        sscanf(l, "swipe %*d %*d %*d %*d %d", &ms);
        swipe(a, b, c, d, ms);
    } else if (sscanf(l, "down %d %d", &a, &b) == 2 || sscanf(l, "move %d %d", &a, &b) == 2) {
        vp_set(a, b, true);
    } else if (!strncmp(l, "up", 2)) {
        vp_set(s_vp_x, s_vp_y, false);
    } else if (sscanf(l, "btn %d", &a) == 1) {
        int ms = 120;
        sscanf(l, "btn %*d %d", &ms);
        if (a >= 1 && a <= 3) {
            buttons_inject(a - 1, true);
            vTaskDelay(pdMS_TO_TICKS(ms));
            buttons_inject(a - 1, false);
        }
    } else if (sscanf(l, "combo %d %d %d", &a, &b, &c) == 3) {
        buttons_inject(a - 1, true);
        buttons_inject(b - 1, true);
        vTaskDelay(pdMS_TO_TICKS(c));
        buttons_inject(a - 1, false);
        buttons_inject(b - 1, false);
    } else if (!strncmp(l, "shot", 4)) {
        int s = 1;
        sscanf(l, "shot %d", &s);
        screenshot(s);
        return;
    } else if (!strncmp(l, "fps", 3)) {
        /* frames rendered during the next N ms (run an animation meanwhile) */
        int ms = 1000;
        sscanf(l, "fps %d", &ms);
        uint32_t f0 = display_frame_count();
        vTaskDelay(pdMS_TO_TICKS(ms));
        uint32_t f = display_frame_count() - f0;
        printf("@M frames=%u in %d ms = %u fps\n", (unsigned)f, ms, (unsigned)(f * 1000 / ms));
    } else if (!strncmp(l, "gpio", 4)) {
        printf("@M levels boot=%d pwr=%d key=%d down=%d%d%d\n", gpio_get_level(9), gpio_get_level(18),
               gpio_get_level(10), buttons_is_down(0), buttons_is_down(1), buttons_is_down(2));
    } else if (!strncmp(l, "mem", 3)) {
        printf("@M free=%u min=%u largest=%u\n", (unsigned)esp_get_free_heap_size(),
               (unsigned)esp_get_minimum_free_heap_size(),
               (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    } else if (!strncmp(l, "home", 4)) {
        display_run_in_ui(home_in_ui, NULL);
    } else if (!strncmp(l, "wake", 4)) {
        wake_screen();
    } else {
        printf("@? %s\n", l);
        return;
    }
    printf("@OK\n");
}

static void remote_task(void *arg)
{
    char line[256];
    int n = 0;
    for (;;) {
        uint8_t ch;
        if (usb_serial_jtag_read_bytes(&ch, 1, portMAX_DELAY) != 1) continue;
        if (ch == '\r') continue;
        if (ch == '\n') {
            line[n] = 0;
            if (n) handle(line);
            n = 0;
        } else if (n < (int)sizeof(line) - 1) {
            line[n++] = ch;
        }
    }
}

void remote_start(void)
{
    usb_serial_jtag_driver_config_t cfg = {.rx_buffer_size = 1024, .tx_buffer_size = 4096};
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return;
    usb_serial_jtag_vfs_use_driver();
    xTaskCreate(remote_task, "remote", 4096, NULL, 3, NULL);
}
