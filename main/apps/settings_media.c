/* Settings: microphone / speaker test and SD card test pages */
#include "settings.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include "audio.h"
#include "sdcard.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

/* ================================================================== audio */
#define REC_MAX_MS 6000
static lv_obj_t *s_au_halo, *s_au_arc, *s_au_btn, *s_au_glyph, *s_au_status, *s_au_sub, *s_au_play;
static lv_timer_t *s_au_timer;
static audio_state_t s_au_last;
static float s_au_lvl;

static void free_later(lv_timer_t *t) { audio_free_recording(); }

static void au_set_mode(audio_state_t st)
{
    lv_color_t col = st == AUDIO_PLAYING ? C_GREEN : C_RED;
    lv_obj_set_style_bg_color(s_au_btn, st == AUDIO_PLAYING ? lv_color_hex(0x30D158) : lv_color_hex(0xFF5A4E), 0);
    lv_obj_set_style_bg_grad_color(s_au_btn, st == AUDIO_PLAYING ? lv_color_hex(0x1E8E3E) : lv_color_hex(0xC41E14), 0);
    lv_obj_set_style_bg_color(s_au_halo, col, 0);
    lv_obj_set_style_arc_color(s_au_arc, col, LV_PART_INDICATOR);
    lv_label_set_text(s_au_glyph, st == AUDIO_IDLE ? ICON_MIC : ICON_STOP);
    if (audio_has_recording() && st == AUDIO_IDLE) lv_obj_remove_state(s_au_play, LV_STATE_DISABLED);
    else lv_obj_add_state(s_au_play, LV_STATE_DISABLED);
}

static void au_tick(lv_timer_t *t)
{
    audio_status_t st;
    audio_get_status(&st);
    if (st.state != s_au_last) {
        s_au_last = st.state;
        au_set_mode(st.state);
    }
    if (audio_take_rec_done()) {
        uint32_t ms = audio_recording_len() * 1000 / AUDIO_RATE;
        os_notify(ICON_MIC, "Recording done", C_RED);
        lv_label_set_text(s_au_status, st.heard_voice ? "Enregistrement prêt" : "Rien entendu ?");
        lv_label_set_text_fmt(s_au_sub, "%u,%u s enregistrées · touchez Rejouer", (unsigned)(ms / 1000),
                              (unsigned)(ms % 1000 / 100));
        lv_obj_remove_state(s_au_play, LV_STATE_DISABLED);
        st_pop_anim(s_au_play);
    }

    /* smoothed level -> halo size */
    float lvl = st.state == AUDIO_IDLE ? 0 : st.level;
    s_au_lvl = lvl > s_au_lvl ? lvl : s_au_lvl * 0.82f;
    int d = 156 + (int)(s_au_lvl * 44);
    lv_obj_set_size(s_au_halo, d, d);
    lv_obj_align(s_au_halo, LV_ALIGN_TOP_MID, 0, 100 - d / 2);
    lv_obj_set_style_bg_opa(s_au_halo, 40 + (int)(s_au_lvl * 110), 0);

    if (st.state == AUDIO_RECORDING) {
        uint32_t ms = st.rec_samples * 1000 / AUDIO_RATE;
        lv_arc_set_value(s_au_arc, ms * 1000 / REC_MAX_MS);
        lv_label_set_text(s_au_status, st.heard_voice ? "Je vous écoute…" : "Parlez…");
        lv_label_set_text_fmt(s_au_sub, "%u,%u s · s'arrête après un silence", (unsigned)(ms / 1000),
                              (unsigned)(ms % 1000 / 100));
    } else if (st.state == AUDIO_PLAYING) {
        uint32_t len = audio_recording_len();
        if (len && st.play_pos) {
            lv_arc_set_value(s_au_arc, (uint64_t)st.play_pos * 1000 / len);
            lv_label_set_text(s_au_status, "Lecture…");
            lv_label_set_text_fmt(s_au_sub, "%u,%u / %u,%u s", (unsigned)(st.play_pos / AUDIO_RATE),
                                  (unsigned)(st.play_pos * 10 / AUDIO_RATE % 10), (unsigned)(len / AUDIO_RATE),
                                  (unsigned)(len * 10 / AUDIO_RATE % 10));
        }
    } else if (lv_arc_get_value(s_au_arc) != 0) {
        lv_arc_set_value(s_au_arc, 0);
    }
}

static void au_btn_cb(lv_event_t *e)
{
    audio_status_t st;
    audio_get_status(&st);
    if (st.state != AUDIO_IDLE) {
        audio_stop();
        return;
    }
    if (audio_record_start(REC_MAX_MS) == ESP_OK) {
        lv_label_set_text(s_au_status, "Parlez…");
        lv_label_set_text(s_au_sub, "");
    } else {
        os_notify(ICON_WARN, "Micro indisponible", C_ORANGE);
    }
}

static void au_play_cb(lv_event_t *e) { audio_play_recording(); }

static void au_beep_cb(lv_event_t *e)
{
    if (audio_beep(1000, 350) == ESP_OK) {
        lv_label_set_text(s_au_status, "Bip 1 kHz");
        lv_label_set_text(s_au_sub, "Test du haut-parleur");
    }
}

static void audio_close(void)
{
    if (s_au_timer) lv_timer_delete(s_au_timer);
    s_au_timer = NULL;
    audio_stop();
    lv_timer_t *t = lv_timer_create(free_later, 600, NULL);   /* once the audio task is idle */
    lv_timer_set_repeat_count(t, 1);
}

void page_audio(void)
{
    lv_obj_t *c = st_page_push("Micro & haut-parleur", audio_close);
    audio_take_rec_done();

    s_au_halo = os_make_box(c);
    lv_obj_set_style_radius(s_au_halo, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_au_halo, 40, 0);
    lv_obj_set_style_bg_color(s_au_halo, C_RED, 0);

    s_au_arc = lv_arc_create(c);
    lv_obj_set_size(s_au_arc, 196, 196);
    lv_obj_align(s_au_arc, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_remove_style(s_au_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_au_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_rotation(s_au_arc, 270);
    lv_arc_set_bg_angles(s_au_arc, 0, 360);
    lv_arc_set_range(s_au_arc, 0, 1000);
    lv_arc_set_value(s_au_arc, 0);
    lv_obj_set_style_arc_width(s_au_arc, 6, 0);
    lv_obj_set_style_arc_width(s_au_arc, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_au_arc, lv_color_hex(0x2C2C2E), 0);

    s_au_btn = os_make_box(c);
    lv_obj_set_size(s_au_btn, 152, 152);
    lv_obj_align(s_au_btn, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_set_style_radius(s_au_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_au_btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_dir(s_au_btn, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_opa(s_au_btn, LV_OPA_80, LV_STATE_PRESSED);
    lv_obj_add_flag(s_au_btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_au_btn, au_btn_cb, LV_EVENT_CLICKED, NULL);
    s_au_glyph = os_label(s_au_btn, &font_icon, C_TEXT, ICON_MIC);
    lv_obj_center(s_au_glyph);

    s_au_status = os_label(c, &font_m, C_TEXT, "Touchez pour enregistrer");
    lv_obj_align(s_au_status, LV_ALIGN_TOP_MID, 0, 208);
    s_au_sub = os_label(c, &font_s, C_TEXT2, "Max 6 s · s'arrête quand vous vous taisez");
    lv_obj_align(s_au_sub, LV_ALIGN_TOP_MID, 0, 246);

    s_au_play = st_button(c, ICON_PLAY, "Rejouer", 0x30D158, 200, au_play_cb);
    lv_obj_align(s_au_play, LV_ALIGN_TOP_MID, -108, 284);
    lv_obj_t *beep = st_button(c, ICON_MUSIC, "Bip", 0x3A3A3C, 200, au_beep_cb);
    lv_obj_align(beep, LV_ALIGN_TOP_MID, 108, 284);
    lv_obj_set_height(s_au_play, 60);
    lv_obj_set_height(beep, 60);

    s_au_lvl = 0;
    s_au_last = (audio_state_t)-1;
    au_tick(NULL);
    s_au_timer = lv_timer_create(au_tick, 40, NULL);
}

/* ================================================================== SD card */
typedef enum { SD_CMD_MOUNT, SD_CMD_BENCH, SD_CMD_UNMOUNT } sd_cmd_t;

#define SD_FILES 6
static struct {
    volatile uint32_t ver;      /* bumped by the worker when results change */
    volatile bool busy;
    esp_err_t err;
    sd_info_t info;
    int nfiles;
    char fname[SD_FILES][40];
    uint32_t fsize[SD_FILES];
    bool fdir[SD_FILES];
    bool bench_done, bench_ok;
    uint32_t wkbs, rkbs;
} s_sd;

static QueueHandle_t s_sd_q;
static lv_obj_t *s_sd_title, *s_sd_sub, *s_sd_spin, *s_sd_bar, *s_sd_usage, *s_sd_info, *s_sd_btn,
                *s_sd_bench, *s_sd_files;
static lv_timer_t *s_sd_timer;
static uint32_t s_sd_seen;

static void sd_scan_files(void)
{
    s_sd.nfiles = 0;
    DIR *d = opendir(SD_MOUNT);
    if (!d) return;
    struct dirent *e;
    char path[300];
    while ((e = readdir(d)) && s_sd.nfiles < SD_FILES) {
        if (e->d_name[0] == '.') continue;
        int i = s_sd.nfiles++;
        strlcpy(s_sd.fname[i], e->d_name, sizeof(s_sd.fname[i]));
        s_sd.fdir[i] = e->d_type == DT_DIR;
        s_sd.fsize[i] = 0;
        snprintf(path, sizeof(path), SD_MOUNT "/%s", e->d_name);
        struct stat st;
        if (!s_sd.fdir[i] && stat(path, &st) == 0) s_sd.fsize[i] = st.st_size;
    }
    closedir(d);
}

static void sd_worker(void *arg)
{
    sd_cmd_t c;
    for (;;) {
        if (xQueueReceive(s_sd_q, &c, portMAX_DELAY) != pdTRUE) continue;
        s_sd.busy = true;
        s_sd.ver++;
        switch (c) {
        case SD_CMD_MOUNT:
            s_sd.bench_done = false;
            s_sd.err = sd_mount();
            if (s_sd.err == ESP_OK) {
                sd_get_info(&s_sd.info);
                sd_scan_files();
            } else {
                memset(&s_sd.info, 0, sizeof(s_sd.info));
                s_sd.nfiles = 0;
            }
            break;
        case SD_CMD_BENCH: {
            bool ok = false;
            esp_err_t e = sd_benchmark(1024 * 1024, &s_sd.wkbs, &s_sd.rkbs, &ok);
            s_sd.bench_ok = e == ESP_OK && ok;
            s_sd.bench_done = true;
            if (e != ESP_OK) s_sd.wkbs = s_sd.rkbs = 0;
            sd_get_info(&s_sd.info);
            break;
        }
        case SD_CMD_UNMOUNT:
            sd_unmount();
            break;
        }
        s_sd.busy = false;
        s_sd.ver++;
    }
}

static void sd_send(sd_cmd_t c)
{
    if (!s_sd_q) {
        s_sd_q = xQueueCreate(4, sizeof(sd_cmd_t));
        xTaskCreate(sd_worker, "sd", 5120, NULL, 4, NULL);
    }
    xQueueSend(s_sd_q, &c, 0);
}

static void fmt_size(char *b, size_t n, uint64_t bytes)
{
    if (bytes >= (1ULL << 30)) snprintf(b, n, "%u,%u Go", (unsigned)(bytes >> 30), (unsigned)((bytes * 10 >> 30) % 10));
    else if (bytes >= (1 << 20)) snprintf(b, n, "%u,%u Mo", (unsigned)(bytes >> 20), (unsigned)((bytes * 10 >> 20) % 10));
    else if (bytes >= 1024) snprintf(b, n, "%u Ko", (unsigned)(bytes >> 10));
    else snprintf(b, n, "%u o", (unsigned)bytes);
}

static void sd_refresh(lv_timer_t *t)
{
    if (s_sd.ver == s_sd_seen) return;
    s_sd_seen = s_sd.ver;
    char a[24], b[24];

    if (s_sd.busy) {
        lv_obj_remove_flag(s_sd_spin, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_state(s_sd_btn, LV_STATE_DISABLED);
        if (!sd_is_mounted()) {
            lv_label_set_text(s_sd_title, "Lecture de la carte…");
            lv_label_set_text(s_sd_sub, "");
        } else {
            lv_label_set_text(s_sd_bench, "Test en cours (1 Mo)…");
        }
        return;
    }
    lv_obj_add_flag(s_sd_spin, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_state(s_sd_btn, LV_STATE_DISABLED);

    if (!sd_is_mounted()) {
        lv_label_set_text(s_sd_title, "Aucune carte");
        lv_label_set_text(s_sd_sub, "Insérez une microSD (FAT32)");
        lv_obj_set_style_text_color(s_sd_title, C_ORANGE, 0);
        st_button_set(s_sd_btn, ICON_SYNC, "Réessayer");
        lv_obj_add_flag(s_sd_info, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_style_text_color(s_sd_title, C_TEXT, 0);
    lv_obj_remove_flag(s_sd_info, LV_OBJ_FLAG_HIDDEN);
    fmt_size(a, sizeof(a), s_sd.info.total_bytes);
    lv_label_set_text_fmt(s_sd_title, "Carte %s", a);
    lv_label_set_text_fmt(s_sd_sub, "%s · %s · %u MHz", s_sd.info.name, s_sd.info.type,
                          (unsigned)(s_sd.info.freq_khz / 1000));
    uint64_t used = s_sd.info.total_bytes - s_sd.info.free_bytes;
    int pct = s_sd.info.total_bytes ? (int)(used * 100 / s_sd.info.total_bytes) : 0;
    lv_bar_set_value(s_sd_bar, pct, LV_ANIM_ON);
    fmt_size(a, sizeof(a), used);
    fmt_size(b, sizeof(b), s_sd.info.free_bytes);
    lv_label_set_text_fmt(s_sd_usage, "%s utilisés · %s libres", a, b);
    st_button_set(s_sd_btn, ICON_BOLT, "Tester la vitesse");

    if (s_sd.bench_done) {
        if (s_sd.wkbs)
            lv_label_set_text_fmt(s_sd_bench, "Écriture %u Ko/s · Lecture %u Ko/s\nVérification : %s",
                                  (unsigned)s_sd.wkbs, (unsigned)s_sd.rkbs, s_sd.bench_ok ? "OK" : "ERREUR");
        else
            lv_label_set_text(s_sd_bench, "Échec du test d'écriture");
        lv_obj_set_style_text_color(s_sd_bench, s_sd.bench_ok ? C_GREEN : C_RED, 0);
    } else {
        lv_label_set_text(s_sd_bench, "Écrit puis relit 1 Mo");
        lv_obj_set_style_text_color(s_sd_bench, C_TEXT2, 0);
    }

    lv_obj_clean(s_sd_files);
    if (!s_sd.nfiles) {
        st_kv(s_sd_files, "Carte vide", "");
    }
    for (int i = 0; i < s_sd.nfiles; i++) {
        if (s_sd.fdir[i]) snprintf(a, sizeof(a), "dossier");
        else fmt_size(a, sizeof(a), s_sd.fsize[i]);
        lv_obj_t *v = st_kv(s_sd_files, s_sd.fname[i], a);
        lv_obj_set_style_text_color(v, C_TEXT2, 0);
        lv_obj_t *k = lv_obj_get_child(lv_obj_get_parent(v), 0);
        lv_obj_set_style_text_color(k, C_TEXT, 0);
        lv_label_set_long_mode(k, LV_LABEL_LONG_DOT);
        lv_obj_set_width(k, 250);
    }
}

static void sd_btn_cb(lv_event_t *e)
{
    if (s_sd.busy) return;
    sd_send(sd_is_mounted() ? SD_CMD_BENCH : SD_CMD_MOUNT);
}

static void sd_close(void)
{
    if (s_sd_timer) lv_timer_delete(s_sd_timer);
    s_sd_timer = NULL;
    sd_send(SD_CMD_UNMOUNT);
}

void page_sd(void)
{
    lv_obj_t *c = st_page_push("Carte SD", sd_close);
    st_list(c);
    os_keep_awake(true);

    lv_obj_t *g = st_group(c, NULL);
    lv_obj_set_height(g, 112);
    lv_obj_t *ic = os_make_box(g);
    lv_obj_add_flag(ic, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(ic, 72, 72);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_set_style_radius(ic, 20, 0);
    lv_obj_set_style_bg_opa(ic, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(ic, lv_color_hex(0x30D158), 0);
    lv_obj_set_style_bg_grad_color(ic, lv_color_hex(0x1E7E34), 0);
    lv_obj_set_style_bg_grad_dir(ic, LV_GRAD_DIR_VER, 0);
    lv_obj_t *gl = os_label(ic, &font_l, C_TEXT, ICON_SD);
    lv_obj_center(gl);
    s_sd_spin = lv_spinner_create(ic);
    lv_obj_set_size(s_sd_spin, 72, 72);
    lv_obj_center(s_sd_spin);
    lv_obj_set_style_arc_width(s_sd_spin, 5, 0);
    lv_obj_set_style_arc_width(s_sd_spin, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(s_sd_spin, LV_OPA_TRANSP, 0);
    lv_obj_set_style_arc_color(s_sd_spin, C_TEXT, LV_PART_INDICATOR);
    s_sd_title = os_label(g, &font_m, C_TEXT, "Lecture de la carte…");
    lv_obj_add_flag(s_sd_title, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(s_sd_title, LV_ALIGN_TOP_LEFT, 104, 24);
    s_sd_sub = os_label(g, &font_s, C_TEXT2, "");
    lv_obj_add_flag(s_sd_sub, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_label_set_long_mode(s_sd_sub, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_sd_sub, 310);
    lv_obj_align(s_sd_sub, LV_ALIGN_TOP_LEFT, 104, 62);

    s_sd_info = os_make_box(c);
    lv_obj_set_size(s_sd_info, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_sd_info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_sd_info, 10, 0);
    g = st_group(s_sd_info, "ESPACE");
    lv_obj_set_style_pad_all(g, 20, 0);
    lv_obj_set_style_pad_row(g, 12, 0);
    s_sd_bar = lv_bar_create(g);
    lv_obj_set_size(s_sd_bar, LV_PCT(100), 18);
    lv_bar_set_range(s_sd_bar, 0, 100);
    lv_obj_set_style_radius(s_sd_bar, 9, 0);
    lv_obj_set_style_radius(s_sd_bar, 9, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_sd_bar, lv_color_hex(0x3A3A3E), 0);
    lv_obj_set_style_bg_opa(s_sd_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_sd_bar, lv_color_hex(0x30D158), LV_PART_INDICATOR);
    s_sd_usage = os_label(g, &font_s, C_TEXT2, "");

    g = st_group(s_sd_info, "VITESSE");
    lv_obj_set_style_pad_all(g, 20, 0);
    s_sd_bench = os_label(g, &font_s, C_TEXT2, "");

    s_sd_files = st_group(s_sd_info, "FICHIERS");

    s_sd_btn = st_button(c, ICON_BOLT, "Tester la vitesse", 0x0A84FF, LV_PCT(100), sd_btn_cb);
    lv_obj_move_to_index(s_sd_btn, 1);
    lv_obj_add_flag(s_sd_info, LV_OBJ_FLAG_HIDDEN);

    memset((void *)&s_sd, 0, sizeof(s_sd));
    s_sd.busy = true;
    s_sd.ver = 1;
    s_sd_seen = 0;
    sd_refresh(NULL);
    s_sd_timer = lv_timer_create(sd_refresh, 100, NULL);
    sd_send(SD_CMD_MOUNT);
}
