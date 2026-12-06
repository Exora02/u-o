/*
 * Claude link state, fed by the USB remote task and read by the Claude app.
 * Everything here may run outside the UI task: LVGL work goes through
 * display_run_in_ui(), the shared state is guarded by a spinlock.
 */
#include "claude_link.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "display.h"
#include "os.h"
#include "remote.h"

#define LINK_TIMEOUT_MS 6500

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static cl_info_t s_info = {.q5 = -1, .q7 = -1};
static int64_t s_last_rx = -100000;
static volatile bool s_viewer;

int64_t claude_link_now_ms(void) { return esp_timer_get_time() / 1000; }

void claude_link_set_viewer(bool open) { s_viewer = open; }

void claude_link_get(cl_info_t *out)
{
    taskENTER_CRITICAL(&s_mux);
    *out = s_info;
    int64_t last = s_last_rx;
    taskEXIT_CRITICAL(&s_mux);
    out->linked = claude_link_now_ms() - last < LINK_TIMEOUT_MS;
}

void claude_link_send(const char *fmt, ...)
{
    char buf[120];
    buf[0] = '\n';   /* start clean even if a log line is half written */
    memcpy(buf + 1, "@C ", 3);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + 4, sizeof(buf) - 6, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    n += 4;
    if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
    buf[n++] = '\n';
    usb_serial_jtag_write_bytes(buf, n, pdMS_TO_TICKS(20));
}

#define PCM_MAX 512
void claude_link_send_pcm(const int16_t *pcm, int n)
{
    /* one line = one ring-buffer write: it never mixes with other lines. Short timeout: the audio
     * task must not stall when nobody reads the port (the block is dropped). */
    static char line[3 + (PCM_MAX * 2 + 2) / 3 * 4 + 1];
    if (n > PCM_MAX) n = PCM_MAX;
    memcpy(line, "@A ", 3);
    size_t l = 3 + remote_b64(line + 3, (const uint8_t *)pcm, n * 2);
    line[l++] = '\n';
    usb_serial_jtag_write_bytes(line, l, pdMS_TO_TICKS(5));
}

/* ------------------------------------------------------------------ notifications */
static char s_note_text[64];
static lv_color_t s_note_color;
static const char *s_note_icon;

static void notify_in_ui(void *arg) { os_notify(s_note_icon, s_note_text, s_note_color); }

static void notify(const char *icon, const char *text, lv_color_t color)
{
    if (!display_running()) return;
    snprintf(s_note_text, sizeof(s_note_text), "%s", text);
    s_note_icon = icon;
    s_note_color = color;
    display_run_in_ui(notify_in_ui, NULL);
}

static void on_state_change(cl_state_t old, cl_state_t now, const char *detail)
{
    if (s_viewer) {
        /* the companion is on screen: light it up when something happens */
        if ((old == CL_IDLE && now != CL_IDLE) || now == CL_WAIT || now == CL_DONE) os_screen_on();
        return;
    }
    if (now == CL_WAIT && old != CL_WAIT)
        notify(ICON_HAND, detail && detail[0] ? detail : "Claude a besoin de toi", lv_color_hex(0xD97757));
    else if (now == CL_DONE && old != CL_DONE)
        notify(ICON_OK, "Claude a terminé", C_GREEN);
}

/* ------------------------------------------------------------------ parser */
static cl_state_t parse_state(const char *s, size_t n)
{
    static const struct { const char *name; cl_state_t st; } map[] = {
        {"idle", CL_IDLE}, {"think", CL_THINK}, {"search", CL_SEARCH}, {"code", CL_CODE},
        {"wait", CL_WAIT}, {"done", CL_DONE}, {"stop", CL_STOPPED},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (strlen(map[i].name) == n && !strncmp(s, map[i].name, n)) return map[i].st;
    return CL_IDLE;
}

void claude_link_rx(const char *a)
{
    int64_t now = claude_link_now_ms();
    taskENTER_CRITICAL(&s_mux);
    s_last_rx = now;
    taskEXIT_CRITICAL(&s_mux);

    if (!strncmp(a, "st ", 3)) {
        const char *p = a + 3;
        size_t n = strcspn(p, " ");
        cl_state_t st = parse_state(p, n);
        const char *detail = p[n] ? p + n + 1 : "";
        bool changed;
        cl_state_t old;
        taskENTER_CRITICAL(&s_mux);
        old = s_info.state;
        changed = st != s_info.state || strncmp(detail, s_info.detail, sizeof(s_info.detail) - 1) != 0;
        if (changed) {
            s_info.state = st;
            snprintf(s_info.detail, sizeof(s_info.detail), "%s", detail);
            s_info.state_seq++;
        }
        taskEXIT_CRITICAL(&s_mux);
        if (changed && st != old) on_state_change(old, st, detail);
    } else if (!strncmp(a, "q ", 2)) {
        int p5 = -1, p7 = -1;
        long s5 = -1, s7 = -1;
        char src = '-';
        if (sscanf(a + 2, "%d %ld %d %ld %c", &p5, &s5, &p7, &s7, &src) >= 4) {
            taskENTER_CRITICAL(&s_mux);
            s_info.q5 = p5 > 100 ? 100 : p5;
            s_info.q7 = p7 > 100 ? 100 : p7;
            s_info.reset5_ms = s5 >= 0 ? now + (int64_t)s5 * 1000 : 0;
            s_info.reset7_ms = s7 >= 0 ? now + (int64_t)s7 * 1000 : 0;
            s_info.qsrc = src == '-' ? 0 : src;
            s_info.quota_seq++;
            taskEXIT_CRITICAL(&s_mux);
        }
    } else if (!strncmp(a, "n ", 2)) {
        int n = atoi(a + 2);
        taskENTER_CRITICAL(&s_mux);
        s_info.sessions = n;
        taskEXIT_CRITICAL(&s_mux);
    } else if (!strncmp(a, "mic ", 4)) {
        bool on = a[4] == '1';
        taskENTER_CRITICAL(&s_mux);
        s_info.mic = on;
        taskEXIT_CRITICAL(&s_mux);
    } else if (!strncmp(a, "msg ", 4)) {
        taskENTER_CRITICAL(&s_mux);
        snprintf(s_info.msg, sizeof(s_info.msg), "%s", a + 4);
        s_info.msg_seq++;
        taskEXIT_CRITICAL(&s_mux);
    } else if (!strncmp(a, "sv ", 3) && a[3]) {
        char k = a[3];
        const char *v = a[4] == ' ' ? a + 5 : "";
        taskENTER_CRITICAL(&s_mux);
        s_info.subj_kind = (k == '-' || !v[0]) ? 0 : k;
        snprintf(s_info.subj, sizeof(s_info.subj), "%s", v);
        taskEXIT_CRITICAL(&s_mux);
    } else if (!strncmp(a, "m ", 2)) {
        int e = 0, f = 0, sw = 0, used = 0;
        if (sscanf(a + 2, "%d %d %d %n", &e, &f, &sw, &used) >= 3 && used > 0) {
            const char *name = a + 2 + used;
            if (!strcmp(name, "-")) name = "";
            taskENTER_CRITICAL(&s_mux);
            bool changed = strncmp(name, s_info.model, sizeof(s_info.model) - 1) != 0;
            s_info.model_swap = changed && sw && s_info.model[0];
            snprintf(s_info.model, sizeof(s_info.model), "%s", name);
            s_info.effort = e < 0 ? 0 : e > 5 ? 5 : e;
            s_info.fast = f != 0;
            s_info.model_seq++;
            taskEXIT_CRITICAL(&s_mux);
        }
    } else if (!strncmp(a, "a ", 2)) {
        int i = -1, used = 0;
        if (sscanf(a + 2, "%d %n", &i, &used) >= 1 && used > 0 && i >= 0 && i < CL_MAX_AGENTS) {
            const char *p = a + 2 + used;
            size_t n = strcspn(p, " ");
            cl_state_t st = parse_state(p, n);
            const char *detail = p[n] ? p + n + 1 : "";
            taskENTER_CRITICAL(&s_mux);
            s_info.agent[i].state = st;
            snprintf(s_info.agent[i].detail, sizeof(s_info.agent[i].detail), "%s", detail);
            taskEXIT_CRITICAL(&s_mux);
        }
    } else if (!strncmp(a, "sw ", 3)) {
        int n = 0, u = 0, mask = -1;
        if (sscanf(a + 3, "%d %d %d", &n, &u, &mask) >= 1) {
            if (n < 0) n = 0;
            if (mask < 0) mask = (1 << (n < CL_MAX_AGENTS ? n : CL_MAX_AGENTS)) - 1;   /* older bridge */
            taskENTER_CRITICAL(&s_mux);
            s_info.agents = n;
            s_info.agent_mask = (uint8_t)(mask & ((1 << CL_MAX_AGENTS) - 1));
            s_info.ultra = u != 0;
            s_info.swarm_seq++;
            taskEXIT_CRITICAL(&s_mux);
        }
    }
    /* "hello" and "ping" only refresh the link timestamp */
}
