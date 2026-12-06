/*
 * "Claude": a desk companion for Claude Code.
 *
 * Claw'd (pixel art, tools/claude_sprites.py) lives on the screen and acts out
 * what Claude Code is doing on the PC, reported in real time by the USB bridge
 * (tools/claude_bridge.py + Claude Code hooks):
 *   idle    he wanders around, blinks, hops, falls asleep after a while
 *   think   scratches his head, funny thoughts in a bubble
 *   search  deerstalker + magnifying glass, sniffing around
 *   code    pulls a top hat, POOF, types furiously behind a keyboard (sweat, code flying)
 *   wait    jumps and waves: Claude needs you
 *   done    happy jumps, confetti
 *   team    sub-agents at work (ultracode, workflows): he splits into mini Claw'ds, one per agent
 *   model   another model takes over: the newcomer fishes him out and takes his place
 *   fast    /fast: the whole scene runs faster
 * Top: 5-hour and weekly usage gauges, the model with its effort level (and a bolt in fast mode).
 * Bottom: launch Claude Code, microphone
 * (tap = toggle, hold = push-to-talk) and the emergency stop (red wave, Claw'd is
 * knocked out).
 * Hardware buttons in this app: BOOT = microphone, KEY = emergency stop
 * (KEY long press = home), PWR unchanged.
 */
#include "app_claude.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "claude_link.h"
#include "claude_sprites.h"
#include "pixel.h"

#define SC        8                    /* Claw'd pixel size */
#define FX        4                    /* small effects pixel size */
#define CL_W      (16 * SC)
#define CL_H      (10 * SC)
#define FLOOR_Y   318                  /* feet line */
#define X_MIN     12
#define X_MAX     (SCREEN_W - 12 - CL_W)
#define TYPE_TOP  (FLOOR_Y - 104)      /* Claw'd behind the keyboard */
#define STAGE_H   352
#define BTN_SZ    74
#define BTN_Y     358
#define SLEEP_AFTER_MS (3 * 60 * 1000)
#define SOUNDS    1
#define MSC       4                    /* mini Claw'd pixel size (team) */
#define MW        (16 * MSC)
#define MH        (10 * MSC)
#define RSC       8                    /* fishing rod pixel size */
#define FAST_SPD  1.75f                /* how much faster the scene runs in fast mode */
#define CHIP_Y    88                   /* model chip, under the gauges */

/* ================================================================== text */
#include "claude_lines.h"
#define N_OF(a) (int)(sizeof(a) / sizeof((a)[0]))

/* ================================================================== actors */
enum {   /* drawing order */
    A_CLAWD, A_CLAWD2, A_M0, A_M5 = A_M0 + 5,
    A_HAT, A_LENS, A_KEYB, A_ROD, A_HOOK, A_BULB, A_FL0, A_FL1,
    A_MH0, A_MH5 = A_MH0 + 5, A_ML0, A_ML5 = A_ML0 + 5,
    A_DOT0, A_DOT1, A_BANG, A_ST0, A_ST1, A_ST2,
    A_P0, A_PL = A_P0 + 27, A_SMOKE, A_POOF, A_N
};
#define NPART (A_PL - A_P0 + 1)

typedef struct {
    const px_sprite_t *spr;
    int16_t x, y;
    uint8_t scale, flags;
    lv_opa_t opa;
    const uint32_t *pal;
    bool on;
    /* what is on screen */
    bool d_on;
    const px_sprite_t *d_spr;
    lv_area_t d_area;
    uint8_t d_flags;
    lv_opa_t d_opa;
    const uint32_t *d_pal;
} actor_t;

typedef struct {
    bool on;
    const px_sprite_t *spr;
    float x, y, vx, vy, g;
    uint32_t t0, life;
    uint8_t sc;
} part_t;

typedef enum {
    M_IDLE, M_SLEEP, M_THINK, M_SEARCH, M_MAGIC, M_TYPE, M_UNMAGIC, M_WAIT, M_DONE, M_LISTEN, M_HAPPY, M_ESTOP,
    M_SWAP, M_SPLIT, M_SWARM, M_MERGE,
} mode_t;

/* ================================================================== state */
static lv_obj_t *s_root, *s_stage, *s_gauge, *s_status, *s_bub, *s_bub_lbl, *s_wave, *s_banner;
static lv_obj_t *s_q_pct[2], *s_q_rst[2];
static lv_obj_t *s_btn_launch, *s_btn_mic, *s_btn_stop;
static lv_timer_t *s_timer;

static actor_t s_act[A_N];
static part_t s_part[NPART];
static uint32_t s_pal_white[PX_PALETTE_SIZE];

static cl_info_t s_li;
static uint32_t s_seen_seq, s_seen_msg;
static mode_t s_mode, s_after_unmagic;
static uint32_t s_t0, s_last_tick, s_last_activity;

/* Claw'd */
static float s_x = 176;
static int s_face = 1;
static int s_yoff;
static const px_sprite_t *s_frame;
static uint8_t s_flags;
static const uint32_t *s_cpal;
static int s_top;            /* top of the sprite (set by the mode) */
static int s_head_top;       /* top of whatever is on his head (bubble anchor) */
static bool s_custom_pos;    /* the mode placed the sprite itself (flight) */
static int s_cx_free;
#define HEAD_UNSET (-9999)

/* idle */
static bool s_walking;
static float s_target;
static uint32_t s_pause_until, s_next_blink, s_hop_t0;
static bool s_hop;

/* bubbles */
static bool s_bub_on, s_bub_thought;
static char s_bub_text[100];
static int s_bub_tail_x;
static uint32_t s_line_next;
static int s_line_last = -1;

/* misc timers */
static uint32_t s_next_fx, s_next_fx2, s_beep2;
static int s_kb_x, s_kb_y;

/* status */
static char s_msg[80];
static uint32_t s_msg_until;

/* quota */
static float s_q_shown[2];
static int s_q_target[2] = {-1, -1};

/* microphone */
static bool s_mic_on, s_mic_latched, s_mic_hw_hold, s_mic_touch_long, s_bridge_mic;

/* emergency stop */
static uint32_t s_es_t0, s_es_hit, s_es_land, s_es_recover;
static uint32_t s_wave_t;   /* wave time of the current frame */
static float s_es_cx0;
static bool s_awake;

/* model chip, palettes, fast mode */
static lv_obj_t *s_chip, *s_chip_dot, *s_chip_name, *s_chip_pips, *s_chip_eff, *s_chip_bolt;
static char s_chip_model[24];
static int s_chip_effort = -1;
static uint32_t s_seen_model;
static bool s_fast_seen;
static uint32_t s_pal_cur[PX_PALETTE_SIZE], s_pal_old[PX_PALETTE_SIZE], s_pal_new[PX_PALETTE_SIZE];
static float s_prev_x;
static uint32_t s_next_streak, s_say_until, s_muse_next;
static bool s_whistle;

/* thinking, searching, typing extras */
static float s_pace_c;
static bool s_pacing;
static uint32_t s_eureka_cyc, s_clue_cyc, s_wipe_cyc;
static int s_wait_seed;

/* model swap scene */
static char s_swap_name[24];     /* the newcomer of the scene (pending or playing) */
static char s_swap_next[24];     /* a later change that came during the scene: it follows */
static bool s_swap_pending, s_swap_next_on, s_swap_next_scene, s_magic_boom;
static bool s_bub_high;          /* this frame, the bubble may go over the model chip */
static float s_sw_xold, s_sw_fx0, s_sw_fx, s_sw_ox, s_sw_oy, s_sw_ovx, s_sw_ovy;
static int s_sw_dir, s_sw_fline, s_sw_oline, s_sw_hline;
static uint32_t s_sw_gone, s_sw_jump, s_sw_land, s_sw_flags;

/* fishing line, drawn on the stage */
static bool s_fl_on, s_fl_d_on;
static lv_point_t s_fl_a, s_fl_b, s_fl_d_a, s_fl_d_b;
static int s_fl_sag, s_fl_d_sag;

/* team of mini Claw'ds, one per sub-agent */
typedef struct {
    bool on;
    float x, tx, x0;
    int face, top;
    cl_state_t st;
    uint32_t t0, born, dying, next_fx, phase;
} mini_t;
static mini_t s_mini[CL_MAX_AGENTS];
static uint32_t s_swarm_off_since, s_shout_next, s_shout_until;
static int s_shout_mini = -1, s_split_line;
static bool s_split_boom;

static void set_mode(mode_t m);
static void chip_set(const char *name, int effort, bool fast, bool anim);
static bool swarm_wanted(void);
static void start_swap(void);
static void model_set(const char *name, bool toast);

/* ================================================================== helpers */
/* the app clock: real time, but it runs faster in fast mode (everything moves quicker) */
static uint32_t s_clock, s_real_last;
static float s_clock_frac, s_spd = 1.0f, s_spd_target = 1.0f;
static inline uint32_t now_ms(void) { return s_clock; }
static inline bool area_eq(const lv_area_t *a, const lv_area_t *b) { return !memcmp(a, b, sizeof(*a)); }
static inline bool area_has(const lv_area_t *a, const lv_point_t *p)
{
    return p->x >= a->x1 && p->x <= a->x2 && p->y >= a->y1 && p->y <= a->y2;
}
static void exec_ty(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

/* style setters invalidate even when nothing changes: only call them on a change */
static void text_color(lv_obj_t *o, lv_color_t c)
{
    if (!lv_color_eq(lv_obj_get_style_text_color(o, 0), c)) lv_obj_set_style_text_color(o, c, 0);
}
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static int rnd(int a, int b) { return (int)lv_rand(a, b); }

static void clock_advance(void)
{
    uint32_t real = lv_tick_get();
    uint32_t d = real - s_real_last;
    s_real_last = real;
    if (d > 200) d = 200;   /* after a pause, no jump */
    s_spd += (s_spd_target - s_spd) * clampf(d / 500.0f, 0, 1);
    float adv = d * s_spd + s_clock_frac;
    uint32_t whole = (uint32_t)adv;
    s_clock_frac = adv - whole;
    s_clock += whole;
}

static int pick(int n, int *last)
{
    int i = rnd(0, n - 1);
    if (n > 1 && i == *last) i = (i + 1) % n;
    *last = i;
    return i;
}

static void sound(int hz, int ms)
{
#if SOUNDS
    audio_beep(hz, ms);
#endif
}

static void put(int a, const px_sprite_t *spr, int x, int y, int scale, uint8_t flags)
{
    actor_t *t = &s_act[a];
    t->spr = spr;
    t->x = x;
    t->y = y;
    t->scale = scale;
    t->flags = flags;
    t->opa = LV_OPA_COVER;
    t->pal = NULL;
    t->on = true;
}

/* x of a prop given its offset from Claw'd when he faces right */
static int prop_x(int rel_px, int w_px) { return s_face > 0 ? (int)s_x + rel_px : (int)s_x + CL_W - rel_px - w_px; }
static uint8_t face_flags(void) { return s_face < 0 ? PX_FLIP_X : 0; }

static void status_msg(const char *text, uint32_t ms)
{
    snprintf(s_msg, sizeof(s_msg), "%s", text);
    s_msg_until = lv_tick_get() + ms;   /* real time: the same duration in fast mode */
}

/* ------------------------------------------------------------------ model families: Claw'd's colours */
typedef struct {
    const char *name;
    uint32_t c, l, s;   /* body, highlight, shade */
} fam_t;

static const fam_t FAMS[] = {
    {"Opus", 0xD97757, 0xEFA184, 0xA9503A},
    {"Sonnet", 0x5B8DEF, 0x9DBBF7, 0x3A5FB0},
    {"Haiku", 0x4CB782, 0x8ED9B0, 0x2F7D56},
    {"Fable", 0xA77BE0, 0xC9A8F0, 0x6E4BA3},
    {"", 0x3FB6B2, 0x86D9D6, 0x2A7F7C},
};

static const fam_t *family(const char *model)
{
    if (!model[0]) return &FAMS[0];
    for (int i = 0; i < N_OF(FAMS) - 1; i++)
        if (!strncmp(model, FAMS[i].name, strlen(FAMS[i].name))) return &FAMS[i];
    return &FAMS[N_OF(FAMS) - 1];
}

static void make_palette(uint32_t *pal, const char *model)
{
    const fam_t *f = family(model);
    memcpy(pal, px_palette, PX_PALETTE_SIZE * sizeof(uint32_t));
    pal[PXC_UP_C] = f->c;
    pal[PXC_UP_L] = f->l;
    pal[PXC_UP_S] = f->s;
}

/* ================================================================== particles */
static void spawn(const px_sprite_t *spr, float x, float y, float vx, float vy, float g, uint32_t life, int sc)
{
    for (int i = 0; i < NPART; i++) {
        part_t *p = &s_part[i];
        if (p->on) continue;
        *p = (part_t){true, spr, x, y, vx, vy, g, now_ms(), life, (uint8_t)sc};
        return;
    }
}

static void particles_clear(void)
{
    for (int i = 0; i < NPART; i++) s_part[i].on = false;
}

static void particles_update(float dt)
{
    uint32_t now = now_ms();
    for (int i = 0; i < NPART; i++) {
        part_t *p = &s_part[i];
        actor_t *a = &s_act[A_P0 + i];
        if (!p->on) {
            a->on = false;
            continue;
        }
        uint32_t age = now - p->t0;
        if (age >= p->life) {
            p->on = false;
            a->on = false;
            continue;
        }
        p->vy += p->g * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        put(A_P0 + i, p->spr, (int)p->x, (int)p->y, p->sc, 0);
        float k = (float)age / p->life;
        if (k > 0.65f) a->opa = (lv_opa_t)(255 * (1 - (k - 0.65f) / 0.35f));
    }
}

/* ================================================================== drawing */
static void abs_area(const lv_area_t *rel, lv_area_t *out)
{
    lv_area_t c;
    lv_obj_get_coords(s_stage, &c);
    *out = *rel;
    lv_area_move(out, c.x1, c.y1);
}

static void fline_area(lv_point_t a, lv_point_t b, int sag, lv_area_t *r)
{
    r->x1 = LV_MIN(a.x, b.x) - 3;
    r->x2 = LV_MAX(a.x, b.x) + 3;
    r->y1 = LV_MIN(a.y, b.y) - 3 + (sag < 0 ? sag : 0);
    r->y2 = LV_MAX(a.y, b.y) + 3 + (sag > 0 ? sag : 0);
}

static void fline_sync(void)
{
    bool same = s_fl_on == s_fl_d_on;
    if (same && s_fl_on)
        same = s_fl_a.x == s_fl_d_a.x && s_fl_a.y == s_fl_d_a.y && s_fl_b.x == s_fl_d_b.x && s_fl_b.y == s_fl_d_b.y &&
               s_fl_sag == s_fl_d_sag;
    if (same) return;
    lv_area_t r, ab;
    if (s_fl_d_on) {
        fline_area(s_fl_d_a, s_fl_d_b, s_fl_d_sag, &r);
        abs_area(&r, &ab);
        lv_obj_invalidate_area(s_stage, &ab);
    }
    if (s_fl_on) {
        fline_area(s_fl_a, s_fl_b, s_fl_sag, &r);
        abs_area(&r, &ab);
        lv_obj_invalidate_area(s_stage, &ab);
    }
    s_fl_d_on = s_fl_on;
    s_fl_d_a = s_fl_a;
    s_fl_d_b = s_fl_b;
    s_fl_d_sag = s_fl_sag;
}

static void actors_sync(void)
{
    for (int i = 0; i < A_N; i++) {
        actor_t *a = &s_act[i];
        lv_area_t r = {0};
        if (a->on) px_area(a->spr, a->x, a->y, a->scale, a->flags, &r);
        bool same = a->on == a->d_on;
        if (same && a->on)
            same = a->spr == a->d_spr && a->flags == a->d_flags && a->opa == a->d_opa && a->pal == a->d_pal &&
                   area_eq(&r, &a->d_area);
        if (same) continue;
        lv_area_t ab;
        if (a->d_on) {
            abs_area(&a->d_area, &ab);
            lv_obj_invalidate_area(s_stage, &ab);
        }
        if (a->on) {
            abs_area(&r, &ab);
            lv_obj_invalidate_area(s_stage, &ab);
        }
        a->d_on = a->on;
        a->d_spr = a->spr;
        a->d_area = r;
        a->d_flags = a->flags;
        a->d_opa = a->opa;
        a->d_pal = a->pal;
    }
    fline_sync();
}

static void stage_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(s_stage, &c);
    px_begin(s_stage);
    /* dotted floor */
    for (int x = 8; x < SCREEN_W - 8; x += 16)
        px_fill(layer, c.x1 + x, c.y1 + FLOOR_Y + 3, c.x1 + x + 7, c.y1 + FLOOR_Y + 5, 0x24242B, LV_OPA_COVER);
    /* fishing line (model swap) */
    if (s_fl_d_on) {
        for (int i = 0; i <= 24; i++) {
            float k = i / 24.0f;
            int x = s_fl_d_a.x + (int)((s_fl_d_b.x - s_fl_d_a.x) * k);
            int y = s_fl_d_a.y + (int)((s_fl_d_b.y - s_fl_d_a.y) * k + s_fl_d_sag * 4 * k * (1 - k));
            px_fill(layer, c.x1 + x - 1, c.y1 + y - 1, c.x1 + x + 1, c.y1 + y + 1, 0xD5D5DE, LV_OPA_COVER);
        }
    }
    for (int i = 0; i < A_N; i++) {
        const actor_t *a = &s_act[i];
        if (a->d_on) px_draw(layer, a->d_spr, c.x1 + a->d_area.x1, c.y1 + a->d_area.y1, a->scale, a->d_flags,
                             a->d_opa, a->d_pal);
    }
}

/* ================================================================== bubble */
static void bubble_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(s_bub, &c);
    px_begin(s_bub);
    const uint32_t W = 0xFFFFFF;
    int tail = s_bub_thought ? 0 : 12;
    int x1 = c.x1, y1 = c.y1, x2 = c.x2, y2 = c.y2 - tail;
    /* pixel-rounded corners: two notches */
    px_fill(layer, x1 + 8, y1, x2 - 8, y2, W, LV_OPA_COVER);
    px_fill(layer, x1 + 4, y1 + 4, x1 + 7, y2 - 4, W, LV_OPA_COVER);
    px_fill(layer, x2 - 7, y1 + 4, x2 - 4, y2 - 4, W, LV_OPA_COVER);
    px_fill(layer, x1, y1 + 8, x1 + 3, y2 - 8, W, LV_OPA_COVER);
    px_fill(layer, x2 - 3, y1 + 8, x2, y2 - 8, W, LV_OPA_COVER);
    if (!s_bub_thought) {
        int tx = c.x1 + s_bub_tail_x;
        px_fill(layer, tx - 8, y2 + 1, tx + 7, y2 + 4, W, LV_OPA_COVER);
        px_fill(layer, tx - 4, y2 + 5, tx + 3, y2 + 8, W, LV_OPA_COVER);
        px_fill(layer, tx - 4, y2 + 9, tx - 1, y2 + 12, W, LV_OPA_COVER);
    }
}

static void nbsp_fr(char *dst, size_t n, const char *src)
{
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 3 < n; i++) {
        const unsigned char *u = (const unsigned char *)src;
        bool nb = false;
        if (src[i] == ' ') {
            unsigned char nx = u[i + 1];
            nb = nx == '?' || nx == '!' || nx == ':' || nx == ';' || (nx == 0xC2 && u[i + 2] == 0xBB) ||
                 (i >= 2 && u[i - 2] == 0xC2 && u[i - 1] == 0xAB);
        }
        if (nb) {
            dst[j++] = (char)0xC2;
            dst[j++] = (char)0xA0;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = 0;
}

static void bubble(const char *raw, bool thought)
{
    char text[sizeof(s_bub_text)];
    nbsp_fr(text, sizeof(text), raw);
    if (s_bub_on && s_bub_thought == thought && !strcmp(text, s_bub_text)) return;
    bool was_on = s_bub_on;
    snprintf(s_bub_text, sizeof(s_bub_text), "%s", text);
    s_bub_on = true;
    s_bub_thought = thought;
    lv_label_set_text(s_bub_lbl, s_bub_text);
    lv_obj_set_style_pad_bottom(s_bub, 10 + (thought ? 0 : 12), 0);
    lv_obj_remove_flag(s_bub, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(s_bub);
    if (!was_on) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_bub);
        lv_anim_set_exec_cb(&a, exec_ty);
        lv_anim_set_values(&a, 14, 0);
        lv_anim_set_duration(&a, 420);
        lv_anim_set_path_cb(&a, os_path_spring);
        lv_anim_start(&a);
    }
}

static void bubble_off(void)
{
    if (!s_bub_on) return;
    s_bub_on = false;
    lv_obj_add_flag(s_bub, LV_OBJ_FLAG_HIDDEN);
}

static void bubble_place(void)
{
    if (!s_bub_on) return;
    if (s_head_top == HEAD_UNSET) s_head_top = FLOOR_Y - CL_H;
    lv_obj_update_layout(s_bub);
    int w = lv_obj_get_width(s_bub), h = lv_obj_get_height(s_bub);
    int cx = (int)s_x + CL_W / 2;
    if (s_custom_pos) cx = s_cx_free;
    int bottom = s_head_top - (s_bub_thought ? 40 : 6);
    int x = cx - w / 2 + (s_bub_thought ? 24 : 0);
    if (x < 6) x = 6;
    if (x > SCREEN_W - 6 - w) x = SCREEN_W - 6 - w;
    int y = bottom - h;
    int top = !s_bub_high && s_chip && !lv_obj_has_flag(s_chip, LV_OBJ_FLAG_HIDDEN)
                  ? CHIP_Y + lv_obj_get_height(s_chip) + 4 : 4;
    if (y < top) y = top;   /* the model chip stays readable */
    if (lv_obj_get_x(s_bub) != x || lv_obj_get_y(s_bub) != y) lv_obj_set_pos(s_bub, x, y);
    int tx = cx - x;
    if (tx < 22) tx = 22;
    if (tx > w - 22) tx = w - 22;
    if (tx != s_bub_tail_x) {
        s_bub_tail_x = tx;
        lv_obj_invalidate(s_bub);
    }
    if (s_bub_thought) {
        put(A_DOT0, &SPR_DOT_S, cx + 14, s_head_top - 14, FX, 0);
        put(A_DOT1, &SPR_DOT_M, cx + 22, s_head_top - 36, FX, 0);
    }
}

/* "Que cache %s ?" + "app.c": a template filled with a value cut to 24 characters */
static size_t cat_n(char *out, size_t n, size_t pos, const char *src, size_t len)
{
    if (pos + 1 >= n) return pos;
    if (len > n - 1 - pos) {
        len = n - 1 - pos;
        while (len && ((unsigned char)src[len] & 0xC0) == 0x80) len--;   /* never cut a character in two */
    }
    memcpy(out + pos, src, len);
    out[pos + len] = 0;
    return pos + len;
}

static void fmt_tpl(char *out, size_t n, const char *tpl, const char *val)
{
    size_t len = strlen(val), cut = 0, pos = 0;
    for (int chars = 0; cut < len && chars < 24; chars++) {
        cut++;
        while (cut < len && ((unsigned char)val[cut] & 0xC0) == 0x80) cut++;
    }
    const char *at = strstr(tpl, "%s");
    out[0] = 0;
    if (!at) {
        cat_n(out, n, 0, tpl, strlen(tpl));
        return;
    }
    pos = cat_n(out, n, pos, tpl, (size_t)(at - tpl));
    pos = cat_n(out, n, pos, val, cut);
    if (cut < len) pos = cat_n(out, n, pos, "…", strlen("…"));
    cat_n(out, n, pos, at + 2, strlen(at + 2));
}

/* time for the next line of a rotation? */
static bool line_due(uint32_t period)
{
    uint32_t now = now_ms();
    if (s_bub_on && (int32_t)(now - s_line_next) < 0) return false;
    s_line_next = now + period;
    return true;
}

/* rotate through a list of lines every `period` ms */
static void lines(const char *const *list, int n, uint32_t period, bool thought)
{
    if (line_due(period)) bubble(list[pick(n, &s_line_last)], thought);
}

/* same, but now and then (pct %) a template about what Claude works on, when its kind fits */
static void lines_subj(const char *const *list, int n, const char *const *tpl, int nt, const char *kinds,
                       uint32_t period, bool thought, int pct)
{
    if (!line_due(period)) return;
    if (nt > 0 && s_li.subj_kind && strchr(kinds, s_li.subj_kind) && s_li.subj[0] && rnd(0, 99) < pct) {
        static int last = -1;
        char b[100];
        fmt_tpl(b, sizeof(b), tpl[pick(nt, &last)], s_li.subj);
        bubble(b, thought);
    } else {
        bubble(list[pick(n, &s_line_last)], thought);
    }
}

/* a speech bubble for a while (the mode's own lines wait) */
static void say(const char *text, uint32_t ms)
{
    bubble(text, false);
    s_say_until = now_ms() + ms;
    s_line_next = s_say_until;
}

/* ================================================================== modes */
static mode_t mode_for(cl_state_t st)
{
    switch (st) {
    case CL_THINK: return M_THINK;
    case CL_SEARCH: return M_SEARCH;
    case CL_CODE: return M_MAGIC;
    case CL_WAIT: return M_WAIT;
    case CL_DONE: return M_DONE;
    default: return M_IDLE;
    }
}

static bool mode_active(mode_t m)
{
    return m == M_THINK || m == M_SEARCH || m == M_MAGIC || m == M_TYPE || m == M_WAIT || m == M_UNMAGIC;
}

/* go to a mode, putting the keyboard away first if needed */
static void request_mode(mode_t m)
{
    if (s_mode == M_ESTOP || s_mode == M_LISTEN) return;   /* they resume by themselves */
    if (s_mode == M_SWAP || s_mode == M_SPLIT || s_mode == M_SWARM || s_mode == M_MERGE) return;
    if (m == M_MAGIC && (s_mode == M_MAGIC || s_mode == M_TYPE)) return;
    if ((s_mode == M_MAGIC || s_mode == M_TYPE) && m != M_MAGIC) {
        s_after_unmagic = m;
        set_mode(M_UNMAGIC);
        return;
    }
    if (s_mode == M_UNMAGIC) {
        s_after_unmagic = m;
        return;
    }
    if (m != s_mode) set_mode(m);
}

/* back to whatever Claude is doing now */
static void resume(void)
{
    if (s_swap_pending && s_swap_name[0] && strcmp(s_swap_name, s_chip_model)) {
        start_swap();
        return;
    }
    s_swap_pending = false;
    if (swarm_wanted()) {
        set_mode(M_SPLIT);
        return;
    }
    mode_t m = s_li.linked ? mode_for(s_li.state) : M_IDLE;
    if (m == M_DONE) m = M_IDLE;
    set_mode(m);
}

static void set_mode(mode_t m)
{
    uint32_t now = now_ms();
    if (s_mode == M_SWAP && m != M_SWAP && (!s_sw_land || s_swap_next_on)) {
        /* the scene was cut short (emergency stop, microphone): the latest model takes over at once */
        if (!s_sw_land) s_x = s_sw_xold;
        s_swap_next_on = false;
        model_set(s_li.model[0] ? s_li.model : s_swap_name, false);
    }
    s_mode = m;
    s_t0 = now;
    s_yoff = 0;
    s_walking = false;
    s_hop = false;
    s_custom_pos = false;
    s_line_next = now;   /* due now (0 would not be after 24 days of uptime) */
    s_next_fx = now;
    s_next_fx2 = now;
    s_say_until = 0;
    s_pacing = false;
    s_eureka_cyc = s_clue_cyc = s_wipe_cyc = 0xFFFFFFFF;
    bubble_off();
    switch (m) {
    case M_IDLE:
        s_pause_until = now + 900;
        s_muse_next = now + rnd(12000, 25000);
        break;
    case M_MAGIC:
        s_magic_boom = false;
        s_face = s_x + CL_W / 2 < SCREEN_W / 2 ? 1 : -1;
        sound(1760, 40);
        break;
    case M_TYPE:
        s_kb_x = (int)s_x - 2 * SC;
        s_kb_y = TYPE_TOP + 7 * SC;
        break;
    case M_UNMAGIC:
        s_kb_x = (int)s_x - 2 * SC;
        s_kb_y = TYPE_TOP + 7 * SC;
        sound(220, 50);
        break;
    case M_WAIT:
        sound(1568, 70);
        s_beep2 = now + 140;
        s_wait_seed = rnd(0, 97);
        break;
    case M_DONE: {
        static const px_sprite_t *const CF[] = {&SPR_CONF_R, &SPR_CONF_Y, &SPR_CONF_B, &SPR_CONF_E, &SPR_CONF_P};
        sound(2093, 60);
        for (int i = 0; i < 14; i++)
            spawn(CF[i % 5], s_x + CL_W / 2 + rnd(-30, 30), FLOOR_Y - CL_H - 10, rnd(-220, 220), -rnd(260, 430), 560,
                  1700, FX);
        break;
    }
    case M_ESTOP:
        particles_clear();
        s_es_t0 = now;
        s_es_hit = s_es_land = s_es_recover = 0;
        s_wave_t = 0;
        lv_obj_remove_flag(s_wave, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(s_wave);
        sound(180, 260);
        break;
    case M_SWAP:
        s_sw_fline = rnd(0, N_OF(L_FISHER) - 1);
        s_sw_oline = rnd(0, N_OF(L_HOOKED) - 1);
        s_sw_hline = rnd(0, N_OF(L_HELLO) - 1);
        s_sw_ovx = s_sw_ovy = 0;
        s_sw_gone = s_sw_jump = s_sw_land = s_sw_flags = 0;
        break;
    case M_SPLIT:
        s_split_boom = false;
        s_split_line = rnd(0, N_OF(L_SWARM) - 1);
        for (int i = 0; i < CL_MAX_AGENTS; i++) s_mini[i].on = false;
        sound(1568, 40);
        break;
    case M_SWARM:
        s_shout_mini = -1;
        s_shout_next = now + 1400;
        break;
    case M_MERGE:
        for (int i = 0; i < CL_MAX_AGENTS; i++) s_mini[i].x0 = s_mini[i].x;
        s_split_boom = false;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ idle */
static void update_idle(uint32_t now, float dt)
{
    if (s_hop) {
        uint32_t h = now - s_hop_t0;
        if (h >= 420) {
            s_hop = false;
        } else {
            s_yoff = -(int)(sinf(3.14159f * h / 420) * 30);
            s_frame = &SPR_CL_JUMP;
            return;
        }
    }
    s_yoff = 0;
    if (s_walking) {
        float d = s_target - s_x;
        float step = 40 * dt;
        s_face = d > 0 ? 1 : -1;
        if (fabsf(d) <= step) {
            s_x = s_target;
            s_walking = false;
            s_pause_until = now + rnd(1400, 4200);
        } else {
            s_x += d > 0 ? step : -step;
        }
        s_frame = (now / 170) % 2 ? &SPR_CL_WALK_A : &SPR_CL_WALK_B;
        if (s_whistle && (int32_t)(now - s_next_fx) >= 0) {
            s_next_fx = now + 650;
            spawn(&SPR_NOTE, s_x + (s_face > 0 ? CL_W - 20 : 4), s_top + 4, s_face * rnd(10, 30), -rnd(40, 70), 0,
                  1300, FX);
        }
        return;
    }
    /* standing: blink now and then, look around */
    if ((int32_t)(now - s_next_blink) >= 0) {
        if ((int32_t)(now - s_next_blink) > 130) s_next_blink = now + rnd(2200, 5200);
        s_frame = &SPR_CL_BLINK;
    } else {
        s_frame = ((now / 1300) % 3) ? &SPR_CL_LOOK : &SPR_CL_STAND;
    }
    if ((int32_t)(now - s_pause_until) >= 0) {
        if (rnd(0, 99) < 15) {
            s_hop = true;
            s_hop_t0 = now;
            s_pause_until = now + rnd(900, 2000);
            return;
        }
        float t;
        do t = rnd(X_MIN, X_MAX); while (fabsf(t - s_x) < 70);
        s_target = t;
        s_walking = true;
        s_whistle = rnd(0, 99) < 35;
    }
    /* a musing now and then */
    if ((int32_t)(now - s_muse_next) >= 0) {
        static int last = -1;
        if (!s_bub_on) say(L_IDLE[pick(N_OF(L_IDLE), &last)], 3600);
        s_muse_next = now + rnd(25000, 50000);
    }
    if (now - s_last_activity > SLEEP_AFTER_MS) set_mode(M_SLEEP);
}

static void update_sleep(uint32_t now)
{
    s_frame = &SPR_CL_SLEEP;
    s_top = FLOOR_Y - 8 * SC + ((now / 1200) % 2 ? 2 : 0);
    if ((int32_t)(now - s_next_fx) >= 0) {
        s_next_fx = now + 1500;
        spawn(&SPR_ZED, s_x + (s_face > 0 ? CL_W - 24 : 8), s_top - 20, 14 * s_face, -26, 0, 2400, 3 + rnd(0, 1));
    }
}

/* ------------------------------------------------------------------ think */
/* a 12 s cycle: scratches his head (question marks), paces with a hand on the head,
 * then a light bulb lights up (eureka), then thinks with his eyes closed */
static void update_think(uint32_t now, uint32_t t, float dt)
{
    uint32_t cyc = t / 12000, c = t % 12000;
    int cx = (int)s_x + CL_W / 2;
    if (c >= 4200 && c < 8000) {
        if (!s_pacing) {
            s_pacing = true;
            s_pace_c = clampf(s_x, X_MIN + 50, X_MAX - 50);
            s_target = s_pace_c + (rnd(0, 1) ? 50 : -50);
        }
        float d = s_target - s_x, step = 34 * dt;
        s_face = d > 0 ? 1 : -1;
        if (fabsf(d) <= step) {
            s_x = s_target;
            s_target = 2 * s_pace_c - s_target;
        } else {
            s_x += d > 0 ? step : -step;
        }
        s_frame = (now / 240) % 2 ? &SPR_CL_PACE_A : &SPR_CL_PACE_B;
    } else if (c >= 8000 && c < 9700 && t > 4000) {
        uint32_t e = c - 8000;
        s_pacing = false;
        s_frame = e < 480 ? &SPR_CL_JUMP : &SPR_CL_HAPPY;
        s_yoff = e < 480 ? -(int)(sinf(3.14159f * e / 480) * 28) : 0;
        int by = s_top - 66 + s_yoff + (e < 180 ? (int)(26 * (1 - e / 180.0f)) : 0);
        put(A_BULB, &SPR_BULB, cx - 21, by, 6, 0);
        if ((int32_t)(now - s_next_fx2) >= 0) {
            s_next_fx2 = now + 140;
            float a = rnd(0, 628) / 100.0f;
            spawn(&SPR_SPARK_S, cx - 6 + 44 * cosf(a), by + 24 + 36 * sinf(a), 60 * cosf(a), 60 * sinf(a), 0, 380, FX);
        }
        if (cyc != s_eureka_cyc) {
            static int last = -1;
            s_eureka_cyc = cyc;
            sound(2637, 50);
            say(L_EUREKA[pick(N_OF(L_EUREKA), &last)], 1500);
        }
        s_head_top = by;
        return;
    } else {
        s_pacing = false;
        if (c >= 9700) s_frame = (t / 700) % 2 ? &SPR_CL_THINK_C : &SPR_CL_THINK_B;
        else s_frame = c % 3600 > 3300 ? &SPR_CL_THINK_C : (t / 420) % 2 ? &SPR_CL_THINK_A : &SPR_CL_THINK_B;
        if ((int32_t)(now - s_next_fx) >= 0) {
            s_next_fx = now + rnd(1100, 1800);
            spawn(&SPR_QUESTION, cx + rnd(-56, 36), s_top - 8, rnd(-18, 18), -55, 0, 1500, FX);
        }
    }
    if (t > 300) lines_subj(L_THINK, N_OF(L_THINK), L_THINK_FILE, N_OF(L_THINK_FILE), "fp", 4200, true, 40);
}

/* ------------------------------------------------------------------ search */
/* a 9 s cycle: sniffing walk leaving footprints, then nose to the ground on a clue */
static void update_search(uint32_t now, uint32_t t, float dt)
{
    uint32_t c = t % 9000;
    bool inspect = t > 3000 && c >= 5600 && c < 7800;
    if (inspect) {
        s_walking = false;
        s_pause_until = now + 400;
    } else if (s_walking) {
        float d = s_target - s_x, step = 24 * dt;
        s_face = d > 0 ? 1 : -1;
        if (fabsf(d) <= step) {
            s_walking = false;
            s_pause_until = now + rnd(900, 2200);
        } else {
            s_x += d > 0 ? step : -step;
        }
        if ((int32_t)(now - s_next_fx2) >= 0) {
            s_next_fx2 = now + 320;
            spawn(&SPR_PRINT, s_x + (s_face > 0 ? 3 * SC : 10 * SC), FLOOR_Y - 5, 0, 0, 0, 2800, FX);
        }
    } else if ((int32_t)(now - s_pause_until) >= 0 && t > 700) {
        float nt;
        do nt = rnd(X_MIN, X_MAX); while (fabsf(nt - s_x) < 60);
        s_target = nt;
        s_walking = true;
    }

    /* hat drops on the head with a bounce */
    int drop = t < 320 ? (int)(-70 * (1 - sinf(1.5708f * t / 320))) : 0;
    put(A_HAT, &SPR_DEERSTALKER, prop_x(0, 16 * SC), s_top - 6 * SC + drop, SC, face_flags());
    s_head_top = s_top - 6 * SC;

    if (inspect) {
        uint32_t k = c - 5600;
        int dip = k < 300 ? (int)(k * 34 / 300) : k > 1900 ? (int)((2200 - k) * 34 / 300) : 34;
        s_frame = &SPR_CL_SEEK_DOWN;
        put(A_LENS, &SPR_LENS, prop_x(9 * SC, 12 * SC), s_top - SC + dip, SC, face_flags());
        if (k >= 1000 && k < 1800) {
            /* beside his head, behind the hat (the bubble is above) */
            int bx = s_face > 0 ? (int)s_x - 22 : (int)s_x + CL_W + 4;
            bx = bx < 4 ? 4 : bx > SCREEN_W - 22 ? SCREEN_W - 22 : bx;
            put(A_BANG, &SPR_BANG, bx, s_head_top + 2 + ((now / 160) % 2 ? -4 : 0), 6, 0);
            if (t / 9000 != s_clue_cyc) {
                s_clue_cyc = t / 9000;
                sound(1760, 30);
            }
        }
    } else {
        bool step = s_walking ? (now / 220) % 2 : 0;
        s_frame = step ? &SPR_CL_SEEK_B : &SPR_CL_SEEK_A;
        int bob = s_walking ? 0 : ((now / 300) % 2 ? -SC / 2 : 0);
        put(A_LENS, &SPR_LENS, prop_x(8 * SC, 12 * SC), s_top - SC + bob, SC, face_flags());
    }

    if (t < 2600) bubble(L_SEARCH[0], false);
    else lines_subj(L_SEARCH + 1, N_OF(L_SEARCH) - 1, L_SEARCH_Q, N_OF(L_SEARCH_Q), "q", 4500, false, 45);
}

/* ------------------------------------------------------------------ code: the magic trick */
static void update_magic(uint32_t now, uint32_t t)
{
    int cx = (int)s_x + CL_W / 2;
    if (t < 380) {
        s_frame = &SPR_CL_REACH;
        s_yoff = (t / 60) % 2 ? -2 : 0;
    } else if (t < 1050) {
        s_frame = &SPR_CL_HOLD;
        int rise = t < 520 ? (int)(4 * SC * (1 - (t - 380) / 140.0f)) : 0;
        int hx = prop_x(11 * SC, 10 * SC);
        put(A_HAT, &SPR_TOP_HAT, hx, s_top - 9 * SC + rise, SC, 0);
        if ((int32_t)(now - s_next_fx) >= 0) {
            s_next_fx = now + 110;
            spawn(&SPR_SPARK_S, hx + rnd(-10, 80), s_top - 9 * SC + rnd(-24, 40), 0, -20, 0, 420, FX);
        }
        if (t > 450) bubble("Abracadabra !", false);
        s_head_top = s_top - 9 * SC;
    } else if (t < 1200) {
        /* the hat is thrown down in front of him */
        float k = (t - 1050) / 150.0f;
        s_frame = &SPR_CL_HAPPY;
        bubble_off();
        put(A_HAT, &SPR_TOP_HAT, prop_x((int)((11 - 8 * k) * SC), 10 * SC), (int)(s_top + (-9 + 10 * k) * SC), SC, 0);
    } else {
        bubble_off();
        if (!s_magic_boom) {
            s_magic_boom = true;
            sound(160, 110);
        }
        static const struct { uint16_t t; const px_sprite_t *s; } SMK[] = {
            {1200, &SPR_SMOKE_0}, {1300, &SPR_SMOKE_1}, {1420, &SPR_SMOKE_2}, {1780, &SPR_SMOKE_3},
            {1980, &SPR_SMOKE_4}, {2180, NULL},
        };
        const px_sprite_t *sm = NULL;
        for (int i = 0; i < 6 && t >= SMK[i].t; i++) sm = SMK[i].s;
        if (t < 1500) {
            s_frame = &SPR_CL_HAPPY;
            put(A_HAT, &SPR_TOP_HAT, prop_x(3 * SC, 10 * SC), s_top + SC, SC, 0);
        } else {
            /* behind the smoke: he is now at his keyboard */
            s_top = TYPE_TOP;
            s_frame = (now / 110) % 2 ? &SPR_CL_TYPE_A : &SPR_CL_TYPE_B;
            put(A_KEYB, (now / 110) % 2 ? &SPR_KEYB_A : &SPR_KEYB_B, (int)s_x - 2 * SC, TYPE_TOP + 7 * SC, SC, 0);
        }
        if (sm) put(A_SMOKE, sm, cx - 13 * SC, FLOOR_Y - 40 - 9 * SC - 8, SC, 0);
        if (t < 2000) put(A_POOF, &SPR_POOF, cx - SPR_POOF.w * 3, FLOOR_Y - 40 - 9 * SC - 60 - (int)(t - 1200) / 20, 6, 0);
        if (!sm) set_mode(M_TYPE);
    }
}

/* a 10 s cycle: steady typing, a burst (flames, steam), then he wipes his brow */
static void update_type(uint32_t now, uint32_t t)
{
    uint32_t c = t % 10000, cyc = t / 10000;
    bool burst = t > 2500 && c >= 6000 && c < 8600;
    bool wipe = c >= 9100 && c < 9700;
    bool hit = (now / (burst ? 55 : 110)) % 2;
    s_top = TYPE_TOP + (hit ? 2 : 0);
    s_frame = wipe ? &SPR_CL_THINK_A : hit ? &SPR_CL_TYPE_A : &SPR_CL_TYPE_B;
    s_kb_x = (int)s_x - 2 * SC;
    int shake = (hit ? 1 : -1) * (burst ? 4 : 2);
    put(A_KEYB, hit ? &SPR_KEYB_A : &SPR_KEYB_B, s_kb_x + shake, TYPE_TOP + 7 * SC, SC, 0);
    s_head_top = TYPE_TOP;
    if (burst) {
        bool f = (now / 90) % 2;
        put(A_FL0, f ? &SPR_FLAME_A : &SPR_FLAME_B, s_kb_x - 24, TYPE_TOP + 7 * SC - 34, 6, 0);
        put(A_FL1, f ? &SPR_FLAME_B : &SPR_FLAME_A, s_kb_x + 20 * SC - 6, TYPE_TOP + 7 * SC - 34, 6, PX_FLIP_X);
    }
    if (wipe && cyc != s_wipe_cyc) {
        bool right = s_face > 0;
        s_wipe_cyc = cyc;
        spawn(&SPR_DROP, s_x + (right ? 13 * SC : 2 * SC), TYPE_TOP + 4, right ? 140 : -140, -160, 620, 900, FX);
    }
    /* sweat, and steam when it gets hot */
    if ((int32_t)(now - s_next_fx) >= 0) {
        bool right = rnd(0, 1);
        s_next_fx = now + (burst ? 260 : 620);
        if (burst && rnd(0, 1))
            spawn(&SPR_DUST, s_x + rnd(3 * SC, 11 * SC), TYPE_TOP - 10, rnd(-20, 20), -80, 0, 900, FX);
        else
            spawn(&SPR_DROP, s_x + (right ? 13 * SC : 2 * SC), TYPE_TOP - 6, right ? rnd(60, 110) : -rnd(60, 110),
                  -rnd(150, 210), 620, 800, FX);
    }
    /* code flying out of the keyboard */
    if ((int32_t)(now - s_next_fx2) >= 0) {
        static const px_sprite_t *const G[] = {&SPR_G_LBRACE, &SPR_G_RBRACE, &SPR_G_LT, &SPR_G_GT, &SPR_G_SLASH,
                                               &SPR_G_SEMI};
        s_next_fx2 = now + (burst ? rnd(90, 160) : rnd(180, 320));
        spawn(G[rnd(0, 5)], s_kb_x + rnd(8, 150), TYPE_TOP + 7 * SC - 10, rnd(-60, 60), -rnd(130, 190), 170, 1100, FX);
    }
    /* words: during the burst and once in the cycle, now and then about the file or the command */
    bool cmd = s_li.subj_kind == 'c';
    if (burst || (c >= 2600 && c < 4400))
        lines_subj(L_CODE, N_OF(L_CODE), cmd ? L_BASH : L_CODE_FILE, cmd ? N_OF(L_BASH) : N_OF(L_CODE_FILE), "fc",
                   2300, false, 50);
    else if (!s_say_until)
        bubble_off();
}

static void update_unmagic(uint32_t now, uint32_t t)
{
    if (t < 150) {
        s_top = TYPE_TOP;
        s_frame = &SPR_CL_TYPE_A;
        put(A_KEYB, &SPR_KEYB_A, s_kb_x, s_kb_y, SC, 0);
    } else {
        s_frame = &SPR_CL_STAND;
    }
    const px_sprite_t *sm = t < 130 ? &SPR_SMOKE_1 : t < 300 ? &SPR_SMOKE_3 : t < 420 ? &SPR_SMOKE_4 : NULL;
    if (sm) put(A_SMOKE, sm, s_kb_x + 80 - 13 * 5, s_kb_y + 24 - 9 * 5, 5, 0);
    if (!sm) {
        mode_t m = s_after_unmagic;
        set_mode(m == M_MAGIC || m == M_TYPE ? M_TYPE : m);
    }
}

/* ------------------------------------------------------------------ wait / done / listen / happy */
static void update_wait(uint32_t now, uint32_t t)
{
    if (s_beep2 && (int32_t)(now - s_beep2) >= 0) {
        s_beep2 = 0;
        sound(2093, 90);
    }
    uint32_t c = t % 640;
    s_yoff = -(int)(sinf(3.14159f * c / 640) * 34);
    s_frame = (now / 160) % 2 ? &SPR_CL_WAVE_A : &SPR_CL_WAVE_B;
    int bx = s_face > 0 ? (int)s_x + CL_W + 4 : (int)s_x - 28;
    s_head_top = FLOOR_Y - CL_H - 38;
    put(A_BANG, &SPR_BANG, bx, s_top + s_yoff - 6 + ((now / 200) % 2 ? -4 : 0), 6, 0);
    /* what Claude needs, and now and then a line to get attention */
    if (t % 5600 < 3400) bubble(s_li.detail[0] ? s_li.detail : "J'ai besoin de toi !", false);
    else bubble(L_WAIT[(t / 5600 + s_wait_seed) % N_OF(L_WAIT)], false);
}

static void update_done(uint32_t now, uint32_t t)
{
    uint32_t c = t % 700;
    bool air = t < 2100;
    s_yoff = air ? -(int)(sinf(3.14159f * c / 700) * 40) : 0;
    s_frame = air && c > 80 && c < 620 ? &SPR_CL_JUMP : &SPR_CL_HAPPY;
    if (air && (int32_t)(now - s_next_fx) >= 0 && c > 300) {
        s_next_fx = now + 700 - c + 300;
        for (int i = 0; i < 3; i++)
            spawn(&SPR_SPARKLE, s_x + CL_W / 2 - 10, s_top + s_yoff - 10, rnd(-140, 140), -rnd(80, 200), 300, 900, FX);
    }
    s_head_top = FLOOR_Y - CL_H - 44;
    if (t > 150) lines(L_DONE, N_OF(L_DONE), 99999, false);
    if (t > 2500) set_mode(M_IDLE);
}

static void update_listen(uint32_t now, uint32_t t)
{
    s_frame = (t / 500) % 2 ? &SPR_CL_LISTEN : &SPR_CL_THINK_B;
    if ((int32_t)(now - s_next_fx) >= 0) {
        /* the louder you speak (board microphone), the more notes fly */
        audio_status_t as;
        audio_get_status(&as);
        s_next_fx = now + (uint32_t)clampf(900.0f - 1400.0f * (as.level - 0.3f), 200.0f, 900.0f);
        bool left = rnd(0, 1);
        spawn(&SPR_NOTE, s_x + (left ? -10 : CL_W - 10), s_top + 10, left ? -rnd(10, 40) : rnd(10, 40), -rnd(50, 90),
              0, 1200, FX);
    }
    bubble(s_mic_latched ? "Je t'écoute… (touche pour finir)" : "Je t'écoute…", false);
}

static void update_happy(uint32_t now, uint32_t t)
{
    s_yoff = t < 450 ? -(int)(sinf(3.14159f * t / 450) * 36) : 0;
    s_frame = t < 450 ? &SPR_CL_JUMP : &SPR_CL_HAPPY;
    s_head_top = FLOOR_Y - CL_H - 40;
    if (t > 1900) resume();
}

/* ------------------------------------------------------------------ emergency stop */
#define WAVE_MS 950

static int wave_front(uint32_t t)
{
    float k = clampf((float)t / WAVE_MS, 0, 1.4f);
    return -220 + (int)(powf(k, 1.25f) * 860);
}

static void wave_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(s_wave, &c);
    px_begin(s_wave);
    uint32_t t = s_wave_t;
    int front = wave_front(t), tail = front - 600;
    if (tail < SCREEN_W) {
        for (int y = 0; y < SCREEN_H; y += 16) {
            int band = y / 16;
            float wob = 26 * sinf(y * 0.045f + t * 0.011f);
            int fx = front + (int)wob, tx = tail + (int)(wob * 0.5f);
            if (fx <= 0 || tx >= SCREEN_W) continue;
            int x0 = tx < 0 ? 0 : tx;
            int Y1 = c.y1 + y, Y2 = Y1 + 15;
            px_fill(layer, c.x1 + x0, Y1, c.x1 + fx - 49, Y2, band % 3 ? 0xB3141B : 0x8E1518, 238);
            px_fill(layer, c.x1 + fx - 48, Y1, c.x1 + fx - 17, Y2, 0xFF453A, 250);
            px_fill(layer, c.x1 + fx - 16, Y1, c.x1 + fx - 1, Y2, band % 2 ? 0xFFFFFF : 0xFFB0AA, LV_OPA_COVER);
            if ((band + t / 70) % 5 == 0) px_fill(layer, c.x1 + fx + 6, Y1 + 4, c.x1 + fx + 13, Y1 + 11, 0xFFFFFF, 220);
            if ((band * 7 + t / 90) % 6 == 0 && tx > 0) px_fill(layer, c.x1 + tx - 16, Y1 + 4, c.x1 + tx - 9, Y1 + 11, 0xFF453A, 200);
        }
    }
    if (t > 700) {
        /* red alarm frame while Claw'd is knocked out */
        int a = 120 + (int)(90 * sinf(t * 0.008f));
        if (a > 0) {
            int b = 10;
            px_fill(layer, c.x1, c.y1, c.x2, c.y1 + b - 1, 0xFF2D2D, a);
            px_fill(layer, c.x1, c.y2 - b + 1, c.x2, c.y2, 0xFF2D2D, a);
            px_fill(layer, c.x1, c.y1 + b, c.x1 + b - 1, c.y2 - b, 0xFF2D2D, a);
            px_fill(layer, c.x2 - b + 1, c.y1 + b, c.x2, c.y2 - b, 0xFF2D2D, a);
        }
    }
}

static void wave_invalidate(uint32_t t)
{
    if (t < WAVE_MS * 14 / 10 + 100) {
        lv_obj_invalidate(s_wave);
        return;
    }
    lv_area_t c, r;
    lv_obj_get_coords(s_wave, &c);
    r = c; r.y2 = c.y1 + 9; lv_obj_invalidate_area(s_wave, &r);
    r = c; r.y1 = c.y2 - 9; lv_obj_invalidate_area(s_wave, &r);
    r = c; r.x2 = c.x1 + 9; lv_obj_invalidate_area(s_wave, &r);
    r = c; r.x1 = c.x2 - 9; lv_obj_invalidate_area(s_wave, &r);
}

static void banner_show(bool on)
{
    if (on == !lv_obj_has_flag(s_banner, LV_OBJ_FLAG_HIDDEN)) return;
    if (!on) {
        lv_obj_add_flag(s_banner, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_banner);
    lv_anim_set_exec_cb(&a, exec_ty);
    lv_anim_set_values(&a, -150, 0);
    lv_anim_set_duration(&a, 650);
    lv_anim_set_path_cb(&a, os_path_spring);
    lv_anim_start(&a);
}

static void estop_end(void)
{
    claude_link_send("reset");
    lv_obj_add_flag(s_wave, LV_OBJ_FLAG_HIDDEN);
    banner_show(false);
    s_act[A_ST0].on = s_act[A_ST1].on = s_act[A_ST2].on = false;
    s_seen_seq = s_li.state_seq;
    resume();
}

static void update_estop(uint32_t now, uint32_t t)
{
    s_wave_t = t;
    wave_invalidate(t);
    if (t > 260) banner_show(true);
    int front = wave_front(t);
    if (!s_es_hit) {
        /* the wave comes from the left: he turns and stares at it */
        s_face = -1;
        s_frame = &SPR_CL_WAVE_A;
        if (front - 60 >= (int)s_x + CL_W / 2) {
            s_es_hit = now;
            s_es_cx0 = s_x + CL_W / 2;
            sound(110, 160);
        }
        return;
    }
    if (!s_es_land) {
        float tau = (now - s_es_hit) / 1000.0f;
        if (tau < 0.08f) {
            s_frame = &SPR_CL_HIT;
            s_cpal = s_pal_white;
            return;
        }
        tau -= 0.08f;
        float cx = clampf(s_es_cx0 + 300 * tau, X_MIN + CL_W / 2, X_MAX + CL_W / 2);
        float cy = FLOOR_Y - CL_H / 2 - (560 * tau - 1080 * tau * tau);
        static const uint8_t SPIN[] = {PX_ROT90, PX_FLIP_X | PX_FLIP_Y, PX_ROT90 | PX_FLIP_X | PX_FLIP_Y, 0};
        uint8_t fl = SPIN[(int)(tau / 0.08f) % 4];
        int32_t w, h;
        px_size(&SPR_CL_HIT, SC, fl, &w, &h);
        s_frame = &SPR_CL_HIT;
        s_flags = fl;
        s_custom_pos = true;
        s_cx_free = (int)cx;
        put(A_CLAWD, s_frame, (int)cx - w / 2, (int)cy - h / 2, SC, fl);
        s_head_top = (int)cy - h / 2;
        if (tau >= 0.52f) {
            s_es_land = now;
            s_x = clampf(cx - CL_W / 2, X_MIN, X_MAX);
            sound(90, 90);
        }
        return;
    }
    if (!s_es_recover) {
        uint32_t l = now - s_es_land;
        s_frame = (now / 170) % 2 ? &SPR_CL_KO_A : &SPR_CL_KO_B;
        s_flags = PX_FLIP_Y | face_flags();
        s_yoff = l < 240 ? -(int)(sinf(3.14159f * l / 240) * 16) : 0;
        for (int i = 0; i < 3; i++) {
            float ang = now * 0.005f + i * 2.094f;
            put(A_ST0 + i, &SPR_STAR, (int)(s_x + CL_W / 2 - 10 + 50 * cosf(ang)), (int)(s_top - 26 + 9 * sinf(ang)),
                FX, 0);
        }
        if (l > 6500) s_es_recover = now;
        return;
    }
    uint32_t r = now - s_es_recover;
    if (r < 400) {
        s_frame = &SPR_CL_JUMP;
        s_yoff = -(int)(sinf(3.14159f * r / 400) * 42);
    } else if (r < 1300) {
        s_frame = &SPR_CL_LOOK;
        s_face = (r / 150) % 2 ? 1 : -1;   /* shakes it off */
        bubble("Ouf… ça secoue.", false);
    } else {
        estop_end();
    }
}

static void estop(void)
{
    if (s_mode == M_ESTOP) return;
    if (s_mic_on) {
        s_mic_on = s_mic_latched = s_mic_hw_hold = s_mic_touch_long = false;
        audio_stream_stop();
        claude_link_send("mic up");
    }
    claude_link_send("stop");
    s_last_activity = now_ms();
    set_mode(M_ESTOP);
}

/* ================================================================== model swap */
/* The newcomer (the new model, in its colours) walks in with a fishing rod, hooks the
 * Claw'd in place, reels him up, flings him off the screen over his shoulder, then
 * jumps to his spot. */
#define SW_WIND    1000
#define SW_CAST    1250
#define SW_HOOK    1560
#define SW_FLING   2380
#define SW_JUMP_MS 820

/* the rod held at (hx, hy) by someone facing `dir`; gives the tip */
static void rod_put(bool fwd, int hx, int hy, int dir, int *tx, int *ty)
{
    const px_sprite_t *sp = fwd ? &SPR_ROD_FWD : &SPR_ROD_UP;
    int ax = fwd ? 0 : 6, ay = fwd ? 11 : 13;   /* handle cell */
    int cx = fwd ? 13 : 1;                       /* tip cell, on row 0 */
    if (dir < 0) {
        ax = sp->w - 1 - ax;
        cx = sp->w - 1 - cx;
    }
    int x = hx - ax * RSC - RSC / 2, y = hy - ay * RSC - RSC / 2;
    put(A_ROD, sp, x, y, RSC, dir < 0 ? PX_FLIP_X : 0);
    *tx = x + cx * RSC + RSC / 2;
    *ty = y + RSC / 2;
}

static void start_swap(void)
{
    s_swap_pending = false;
    memcpy(s_pal_old, s_pal_cur, sizeof(s_pal_old));
    make_palette(s_pal_new, s_swap_name);
    s_sw_xold = s_x;
    bool from_right = s_x + CL_W / 2 <= SCREEN_W / 2;   /* the newcomer comes from the side with room */
    s_sw_dir = from_right ? -1 : 1;                      /* and faces the old one */
    s_sw_fx = from_right ? fminf(X_MAX, s_x + 190) : fmaxf(X_MIN, s_x - 190);
    s_sw_fx0 = from_right ? SCREEN_W + 20 : -CL_W - 20;
    set_mode(M_SWAP);
}

static void update_swap(uint32_t now, uint32_t t, float dt)
{
    const int dir = s_sw_dir, ftop = FLOOR_Y - CL_H, otop = FLOOR_Y - CL_H;
    s_custom_pos = true;
    s_cpal = s_pal_old;

    /* ---- landed: the newcomer is the Claw'd now */
    if (s_sw_land) {
        uint32_t l = now - s_sw_land;
        s_custom_pos = false;
        s_cpal = s_pal_cur;
        s_x = s_sw_xold;
        s_frame = l < 260 ? &SPR_CL_STAND : &SPR_CL_HAPPY;
        s_head_top = FLOOR_Y - CL_H - 10;
        if (l > 200) {
            char b[100];
            fmt_tpl(b, sizeof(b), L_HELLO[s_sw_hline], s_swap_name);
            bubble(b, false);
        }
        if (l > 2100) {
            /* a change that came during the scene: another scene, or just the new colours */
            if (s_swap_next_on) {
                s_swap_next_on = false;
                if (strcmp(s_swap_next, s_chip_model)) {
                    if (s_swap_next_scene) {
                        snprintf(s_swap_name, sizeof(s_swap_name), "%s", s_swap_next);
                        s_swap_pending = true;
                    } else {
                        model_set(s_swap_next, true);
                    }
                }
            }
            resume();
        }
        return;
    }

    /* ---- the newcomer */
    float fx = s_sw_fx;
    const px_sprite_t *ff = &SPR_CL_CAST;
    int fyoff = 0, fface = dir;
    if (t < SW_WIND) {
        float k = t / (float)SW_WIND;
        k = 1 - (1 - k) * (1 - k);
        fx = s_sw_fx0 + (s_sw_fx - s_sw_fx0) * k;
        ff = (now / 140) % 2 ? &SPR_CL_WALK_A : &SPR_CL_WALK_B;
    } else if (t >= SW_FLING && t < SW_FLING + 260) {
        ff = &SPR_CL_JUMP;
        fyoff = -(int)(sinf(3.14159f * (t - SW_FLING) / 260) * 14);
    } else if (t >= SW_FLING) {
        ff = &SPR_CL_HAPPY;
    }
    int hx = dir > 0 ? (int)fx + 29 * SC / 2 : (int)fx + 3 * SC / 2;   /* his front claw */
    int hy = ftop + fyoff + 2 * SC;
    if (t >= SW_HOOK && t < SW_FLING) hy -= (int)(22 * clampf((t - SW_HOOK) / 600.0f, 0, 1));   /* reeling: rod up */
    if (!s_sw_jump && t > SW_FLING + 300 && ((s_sw_gone && now - s_sw_gone > 250) || t > SW_FLING + 2400)) {
        s_sw_jump = now;
        spawn(&SPR_DUST, hx - 8, hy - 40, 0, -30, 0, 500, 6);   /* the rod goes away */
        sound(523, 60);
    }
    if (s_sw_jump) {
        float k = clampf((now - s_sw_jump) / (float)SW_JUMP_MS, 0, 1);
        fx = s_sw_fx + (s_sw_xold - s_sw_fx) * k;
        fyoff = -(int)(sinf(3.14159f * k) * 130);
        fface = s_sw_xold >= s_sw_fx ? 1 : -1;
        ff = &SPR_CL_JUMP;
        if (k >= 1) {
            s_sw_land = now;
            memcpy(s_pal_cur, s_pal_new, sizeof(s_pal_cur));
            chip_set(s_swap_name, s_li.effort, s_li.fast, true);
            if (s_stage) lv_obj_invalidate(s_stage);   /* the minis share the palette */
            for (int i = 0; i < 6; i++)
                spawn(&SPR_DUST, s_sw_xold + CL_W / 2 + (i < 3 ? -76 : 60), FLOOR_Y - 12, (i < 3 ? -1 : 1) * rnd(40, 90),
                      -rnd(20, 60), 0, 600, FX);
            sound(196, 70);
            s_act[A_CLAWD].on = false;
            s_custom_pos = false;
            s_cpal = s_pal_cur;
            s_x = s_sw_xold;
            s_frame = &SPR_CL_STAND;
            return;
        }
    }
    put(A_CLAWD2, ff, (int)fx, ftop + fyoff, SC, fface < 0 ? PX_FLIP_X : 0);
    s_act[A_CLAWD2].pal = s_pal_new;
    int fcx = (int)fx + CL_W / 2;

    int tipx = 0, tipy = 0;
    if (!s_sw_jump) rod_put(t >= SW_CAST && t < SW_FLING, hx, hy, dir, &tipx, &tipy);

    /* ---- the old Claw'd */
    float ocx = s_sw_xold + CL_W / 2.0f;
    if (t < SW_HOOK) {
        const px_sprite_t *of = t < 450 ? &SPR_CL_STAND : t < SW_CAST ? &SPR_CL_LOOK : &SPR_CL_WAVE_A;
        put(A_CLAWD, of, (int)s_sw_xold, otop, SC, -dir < 0 ? PX_FLIP_X : 0);
        if (t >= 520 && !(s_sw_flags & 1)) {
            s_sw_flags |= 1;
            spawn(&SPR_QUESTION, ocx - 10, otop - 34, 0, -40, 0, 900, FX);
        }
        if (t >= SW_CAST) {
            /* the hook flies over to him */
            float k = clampf((t - SW_CAST) / (float)(SW_HOOK - SW_CAST), 0, 1);
            int hkx = tipx + (int)((ocx - tipx) * k);
            int hky = tipy + (int)((otop - 12 - tipy) * k) - (int)(sinf(3.14159f * k) * 60);
            put(A_HOOK, &SPR_HOOK, hkx - 8, hky, FX, dir > 0 ? 0 : PX_FLIP_X);
            s_fl_on = true;
            s_fl_a = (lv_point_t){tipx, tipy};
            s_fl_b = (lv_point_t){hkx, hky};
            s_fl_sag = 12;
        }
        if (t >= SW_WIND) {
            s_cx_free = fcx;
            s_head_top = ftop - 4;
            bubble(L_FISHER[s_sw_fline], false);
        }
    } else if (t < SW_FLING) {
        /* hooked: lifted and swinging on the line */
        if (!(s_sw_flags & 2)) {
            s_sw_flags |= 2;
            sound(988, 70);
        }
        /* the line shortens: from his head on the floor to just under the rod tip, swinging */
        uint32_t h = t - SW_HOOK;
        float k = clampf(h / 600.0f, 0, 1);
        k = 1 - (1 - k) * (1 - k);
        float hx0 = ocx, hy0 = otop - 14;                          /* where the hook bit him */
        float hx1 = tipx + 16 * sinf(h * 0.014f), hy1 = tipy + 22;  /* hanging under the tip */
        float lx = hx0 + (hx1 - hx0) * k, ly = hy0 + (hy1 - hy0) * k;
        if (h < 160) ly -= sinf(3.14159f * h / 160) * 10;          /* the jolt */
        int otp = (int)ly + 14;
        float ox = lx, oy = otp + CL_H / 2.0f;
        put(A_CLAWD, &SPR_CL_SHOCK, (int)ox - CL_W / 2, otp, SC, -dir < 0 ? PX_FLIP_X : 0);
        put(A_HOOK, &SPR_HOOK, (int)lx - 8, (int)ly, FX, dir > 0 ? 0 : PX_FLIP_X);
        if (h < 400) put(A_BANG, &SPR_BANG, (int)ox + (dir > 0 ? -84 : 60), otp - 40, 6, 0);
        s_fl_on = true;
        s_fl_a = (lv_point_t){tipx, tipy};
        s_fl_b = (lv_point_t){(int)lx, (int)ly};
        s_fl_sag = k < 1 ? 3 : 1;
        s_sw_ox = ox;
        s_sw_oy = oy;
        s_cx_free = (int)ox;
        s_head_top = LV_MIN((int)ly - 6, tipy - 6);   /* above the rod tip: the line stays visible */
        s_bub_high = true;
        bubble(L_HOOKED[s_sw_oline], false);
    } else if (!s_sw_gone) {
        /* yanked off the screen, over the newcomer's shoulder */
        if (!(s_sw_flags & 4)) {
            s_sw_flags |= 4;
            s_sw_ovx = -dir * 560;
            s_sw_ovy = -760;
            sound(330, 120);
            bubble_off();
        }
        s_sw_ovy += 1400 * dt;
        s_sw_ox += s_sw_ovx * dt;
        s_sw_oy += s_sw_ovy * dt;
        static const uint8_t SPIN[] = {PX_ROT90, PX_FLIP_X | PX_FLIP_Y, PX_ROT90 | PX_FLIP_X | PX_FLIP_Y, 0};
        uint8_t fl = SPIN[(t / 70) % 4];
        int32_t w, h;
        px_size(&SPR_CL_SHOCK, SC, fl, &w, &h);
        put(A_CLAWD, &SPR_CL_SHOCK, (int)s_sw_ox - w / 2, (int)s_sw_oy - h / 2, SC, fl);
        if (s_sw_ox < -90 || s_sw_ox > SCREEN_W + 90 || s_sw_oy > SCREEN_H + 90) {
            /* "ding": a star where he left */
            int sx = (int)clampf(s_sw_ox, 16, SCREEN_W - 46), sy = (int)clampf(s_sw_oy, 16, FLOOR_Y - 60);
            s_sw_gone = now;
            spawn(&SPR_STAR, sx, sy, 0, 0, 0, 700, 6);
            for (int i = 0; i < 4; i++) spawn(&SPR_SPARK_S, sx + 10, sy + 10, rnd(-120, 120), rnd(-120, 120), 0, 500, FX);
            sound(2093, 50);
        }
    }
    if (s_sw_gone) s_act[A_CLAWD].on = false;
}

/* ================================================================== team (sub-agents) */
static bool swarm_wanted(void)
{
    return s_li.linked && (s_li.agents >= 2 || (s_li.agents >= 1 && s_li.ultra));
}

/* the slots in use: the bridge keeps each agent in its slot, so a mini stays the same agent */
static int team_slots(int *slot)
{
    int n = 0;
    for (int i = 0; i < CL_MAX_AGENTS; i++)
        if (s_li.agent_mask & (1u << i)) slot[n++] = i;
    return n;
}

static float slot_x(int i, int n) { return 12 + (SCREEN_W - 24) * (i + 0.5f) / n - MW / 2.0f; }

static void minis_off(void)
{
    for (int i = 0; i < CL_MAX_AGENTS; i++) s_mini[i].on = false;
}

/* the smoke of a split or a merge, `ts` ms after it started; false when it is over */
static bool smoke_at(int cx, uint32_t ts)
{
    static const struct { uint16_t t; const px_sprite_t *s; } SMK[] = {
        {0, &SPR_SMOKE_0}, {100, &SPR_SMOKE_1}, {220, &SPR_SMOKE_2}, {580, &SPR_SMOKE_3}, {780, &SPR_SMOKE_4},
        {980, NULL},
    };
    const px_sprite_t *sm = NULL;
    for (int i = 0; i < 6 && ts >= SMK[i].t; i++) sm = SMK[i].s;
    if (sm) put(A_SMOKE, sm, cx - 13 * SC, FLOOR_Y - 40 - 9 * SC - 8, SC, 0);
    return sm != NULL;
}

static void shout(int i)
{
    static int last = -1;
    s_shout_mini = i;
    s_shout_until = now_ms() + 1700;
    bubble(L_SHOUT[pick(N_OF(L_SHOUT), &last)], false);
    sound(1320 + 110 * i, 25);
}

/* the minis follow the agents the bridge reports: new ones pop in, finished ones vanish,
 * the others spread out again */
static void team_sync(uint32_t now)
{
    int slot[CL_MAX_AGENTS], n = team_slots(slot);
    if (!n) {
        /* all done: they wait, idle, for the merge that gathers them */
        for (int i = 0; i < CL_MAX_AGENTS; i++)
            if (s_mini[i].on && !s_mini[i].dying && s_mini[i].st != CL_IDLE) {
                s_mini[i].st = CL_IDLE;
                s_mini[i].t0 = now;
            }
        return;
    }
    for (int i = 0, r = 0; i < CL_MAX_AGENTS; i++) {
        mini_t *m = &s_mini[i];
        if (r < n && slot[r] == i) {
            if (!m->on || m->dying) {
                float x = m->on ? m->x : slot_x(r, n);
                memset(m, 0, sizeof(*m));
                m->on = true;
                m->x = x;
                m->face = 1;
                m->born = now;
                m->phase = rnd(0, 997);
                m->st = s_li.agent[i].state;
                m->t0 = m->next_fx = now;
                spawn(&SPR_DUST, m->x + MW / 2 - 8, FLOOR_Y - 16, 0, -30, 0, 500, FX);
            }
            m->tx = slot_x(r, n);
            if (s_li.agent[i].state != m->st) {
                m->st = s_li.agent[i].state;
                m->t0 = now;
            }
            r++;
        } else if (m->on && !m->dying) {
            m->dying = now;
        }
    }
}

static void mini_update(int i, uint32_t now, float dt, bool all_wave)
{
    mini_t *m = &s_mini[i];
    if (!m->on) return;
    uint32_t ph = now + m->phase;
    int top = FLOOR_Y - MH, yoff = 0;
    if (m->dying) {
        uint32_t k = now - m->dying;
        if (k >= 600) {
            m->on = false;
            for (int j = 0; j < 3; j++)
                spawn(&SPR_SPARKLE, m->x + MW / 2 - 10, top - 20, rnd(-90, 90), -rnd(60, 140), 200, 700, FX);
            return;
        }
        m->top = top - (int)(k * 0.16f);
        put(A_M0 + i, &SPR_CL_JUMP, (int)m->x, m->top, MSC, 0);
        s_act[A_M0 + i].pal = s_pal_cur;
        s_act[A_M0 + i].opa = (lv_opa_t)(255 - k * 255 / 600);
        return;
    }
    float goal = m->tx;
    if (m->st == CL_SEARCH && !all_wave) goal += 22 * sinf(ph * 0.0012f);
    float d = goal - m->x, step = 80 * dt;
    bool moving = fabsf(d) > 2;
    if (fabsf(d) <= step) m->x = goal;
    else m->x += d > 0 ? step : -step;
    if (fabsf(d) > 3) m->face = d > 0 ? 1 : -1;
    uint8_t fl = m->face < 0 ? PX_FLIP_X : 0;
    const px_sprite_t *f;
    if (all_wave || m->st == CL_WAIT) {
        yoff = -(int)(sinf(3.14159f * (ph % 640) / 640) * 18);
        f = (ph / 160) % 2 ? &SPR_CL_WAVE_A : &SPR_CL_WAVE_B;
        if (m->st == CL_WAIT) put(A_ML0 + i, &SPR_BANG, (int)m->x + (m->face > 0 ? MW : -14), top + yoff - 10, 3, 0);
    } else if (m->st == CL_SEARCH) {
        f = moving && (ph / 200) % 2 ? &SPR_CL_SEEK_B : &SPR_CL_SEEK_A;
        put(A_MH0 + i, &SPR_DEERSTALKER, (int)m->x, top - 6 * MSC, MSC, fl);
        put(A_ML0 + i, &SPR_LENS, m->face > 0 ? (int)m->x + 8 * MSC : (int)m->x - 4 * MSC, top - MSC, MSC, fl);
    } else if (m->st == CL_CODE) {
        bool hit = (ph / 90) % 2;
        top = FLOOR_Y - 13 * MSC + (hit ? 1 : 0);
        f = hit ? &SPR_CL_TYPE_A : &SPR_CL_TYPE_B;
        fl = 0;
        put(A_MH0 + i, hit ? &SPR_KEYB_A : &SPR_KEYB_B, (int)m->x - 2 * MSC + (hit ? 1 : -1), FLOOR_Y - 6 * MSC, MSC, 0);
        if ((int32_t)(now - m->next_fx) >= 0) {
            static const px_sprite_t *const G[] = {&SPR_G_LBRACE, &SPR_G_RBRACE, &SPR_G_LT, &SPR_G_GT, &SPR_G_SLASH,
                                                   &SPR_G_SEMI};
            m->next_fx = now + rnd(260, 520);
            if (rnd(0, 3))
                spawn(G[rnd(0, 5)], m->x + rnd(0, MW - 8), FLOOR_Y - 7 * MSC, rnd(-40, 40), -rnd(90, 140), 160, 800, 2);
            else
                spawn(&SPR_DROP, m->x + (rnd(0, 1) ? MW - 6 : 2), top, rnd(-60, 60), -rnd(90, 130), 500, 600, 2);
        }
    } else if (m->st == CL_THINK) {
        f = moving ? ((ph / 150) % 2 ? &SPR_CL_WALK_A : &SPR_CL_WALK_B)
                   : (ph / 450) % 2 ? &SPR_CL_THINK_A : &SPR_CL_THINK_B;
        if ((int32_t)(now - m->next_fx) >= 0) {
            m->next_fx = now + rnd(1400, 2400);
            spawn(&SPR_QUESTION, m->x + MW / 2 - 5 + rnd(-8, 8), top - 16, rnd(-8, 8), -45, 0, 1200, 2);
        }
    } else {
        f = moving ? ((ph / 150) % 2 ? &SPR_CL_WALK_A : &SPR_CL_WALK_B)
                   : (ph / 1300) % 4 ? &SPR_CL_STAND : &SPR_CL_BLINK;
    }
    int y = top + yoff;
    uint32_t b = now - m->born;
    if (b < 320) y -= (int)(sinf(3.14159f * b / 320) * 26);   /* pops in */
    put(A_M0 + i, f, (int)m->x, y, MSC, fl);
    s_act[A_M0 + i].pal = s_pal_cur;
    m->top = y - (m->st == CL_SEARCH ? 6 * MSC : 0);
}

/* he jumps, POOF, and the minis fly out of the smoke to their places */
static void update_split(uint32_t now, uint32_t t, float dt)
{
    int slot[CL_MAX_AGENTS], n = team_slots(slot), cx = (int)s_x + CL_W / 2;
    if (!n) slot[n++] = 0;   /* the agents already left: one mini, merged back soon */
    s_head_top = FLOOR_Y - CL_H - 50;
    if (t < 380) {
        s_frame = &SPR_CL_JUMP;
        s_yoff = -(int)(sinf(3.14159f * t / 760) * 44);
        if (t > 40) bubble(L_SWARM[s_split_line], false);
        return;
    }
    s_custom_pos = true;
    s_act[A_CLAWD].on = false;
    s_cx_free = cx;
    if (!s_split_boom) {
        s_split_boom = true;
        sound(160, 110);
    }
    smoke_at(cx, t - 380);
    for (int r = 0; r < n; r++) {
        float k = clampf(((int)t - 420 - r * 90) / 520.0f, 0, 1);
        if (k <= 0) continue;
        float x = cx - MW / 2 + (slot_x(r, n) - (cx - MW / 2)) * k;
        int y = FLOOR_Y - MH - (int)(sinf(3.14159f * k) * 110);
        put(A_M0 + slot[r], k < 1 ? &SPR_CL_JUMP : &SPR_CL_HAPPY, (int)x, y, MSC, 0);
        s_act[A_M0 + slot[r]].pal = s_pal_cur;
    }
    if (t > 420u + n * 90 + 520 + 200) {
        for (int i = 0; i < CL_MAX_AGENTS; i++) memset(&s_mini[i], 0, sizeof(s_mini[i]));
        for (int r = 0; r < n; r++) {
            mini_t *m = &s_mini[slot[r]];
            m->on = true;
            m->x = m->tx = slot_x(r, n);
            m->face = 1;
            m->born = now - 1000;
            m->phase = rnd(0, 997);
            m->st = s_li.agent_mask ? s_li.agent[slot[r]].state : CL_IDLE;
            m->t0 = now;
            m->next_fx = now + rnd(0, 600);
        }
        set_mode(M_SWARM);
        s_custom_pos = true;   /* no big Claw'd on this frame either */
        s_act[A_CLAWD].on = false;
        for (int i = 0; i < CL_MAX_AGENTS; i++) mini_update(i, now, dt, false);
    }
}

static void update_swarm(uint32_t now, uint32_t t, float dt)
{
    s_custom_pos = true;
    s_act[A_CLAWD].on = false;
    team_sync(now);
    bool wait = s_li.state == CL_WAIT;
    for (int i = 0; i < CL_MAX_AGENTS; i++) mini_update(i, now, dt, wait);
    if (wait) {
        /* Claude needs the user: the whole team waves */
        s_shout_mini = -1;
        s_cx_free = SCREEN_W / 2;
        s_head_top = FLOOR_Y - MH - 40;
        bubble(s_li.detail[0] ? s_li.detail : "On a besoin de toi !", false);
        return;
    }
    if (s_shout_mini >= 0) {
        mini_t *m = &s_mini[s_shout_mini];
        if (!m->on || m->dying || (int32_t)(now - s_shout_until) >= 0) {
            s_shout_mini = -1;
            bubble_off();
            s_shout_next = now + rnd(1500, 3200);
        } else {
            s_cx_free = (int)m->x + MW / 2;
            s_head_top = m->top - 2;
        }
    } else {
        if (s_bub_on) bubble_off();
        if ((int32_t)(now - s_shout_next) >= 0) {
            int cand[CL_MAX_AGENTS], nc = 0;
            for (int i = 0; i < CL_MAX_AGENTS; i++)
                if (s_mini[i].on && !s_mini[i].dying) cand[nc++] = i;
            if (nc) {
                int i = cand[rnd(0, nc - 1)];
                shout(i);
                s_cx_free = (int)s_mini[i].x + MW / 2;
                s_head_top = s_mini[i].top - 2;
            } else {
                s_shout_next = now + 1000;
            }
        }
    }
}

/* the minis jump back together, POOF, and the big Claw'd is back */
static void update_merge(uint32_t now, uint32_t t)
{
    int cx = SCREEN_W / 2;
    if (t < 560) {
        float k = clampf(t / 520.0f, 0, 1);
        s_custom_pos = true;
        s_act[A_CLAWD].on = false;
        for (int i = 0; i < CL_MAX_AGENTS; i++) {
            mini_t *m = &s_mini[i];
            if (!m->on || m->dying) continue;
            float x = m->x0 + (cx - MW / 2 - m->x0) * k;
            put(A_M0 + i, &SPR_CL_JUMP, (int)x, FLOOR_Y - MH - (int)(sinf(3.14159f * k) * 90), MSC, 0);
            s_act[A_M0 + i].pal = s_pal_cur;
        }
    } else {
        minis_off();
        s_x = cx - CL_W / 2;
        s_frame = t < 900 ? &SPR_CL_JUMP : &SPR_CL_HAPPY;
        s_yoff = t < 900 ? -(int)(sinf(3.14159f * (t - 560) / 680) * 30) : 0;
        s_head_top = FLOOR_Y - CL_H - 40;
        if (t > 700) bubble("Toute l'équipe est rentrée !", false);
    }
    if (t >= 480) {
        if (!s_split_boom) {
            s_split_boom = true;
            sound(160, 110);
        }
        smoke_at(cx, t - 480);
    }
    if (t > 2100) resume();
}

/* ================================================================== microphone */
static void mic_start(bool latched)
{
    if (s_mic_on || s_mode == M_ESTOP) return;
    s_mic_on = true;
    s_mic_latched = latched;
    s_last_activity = now_ms();
    claude_link_send("mic down");
    sound(1320, 40);
    audio_stream_start(claude_link_send_pcm);   /* the board's microphone, live, to the PC */
    if (s_mode == M_MAGIC || s_mode == M_TYPE || s_mode == M_UNMAGIC) {
        s_mode = M_IDLE;   /* drop the keyboard without the smoke */
    }
    set_mode(M_LISTEN);
}

static void mic_stop(void)
{
    if (!s_mic_on) return;
    s_mic_on = s_mic_latched = false;
    audio_stream_stop();
    claude_link_send("mic up");
    sound(880, 40);
    if (s_mode == M_LISTEN) resume();
}

/* ================================================================== quota */
static uint32_t seg_color(int i)
{
    static const uint32_t C[] = {0x30D158, 0x30D158, 0x30D158, 0x3FD553, 0x5ED94C, 0x7EDC44, 0x9DDF3C, 0xBDE233,
                                 0xDCE52A, 0xF5DF16, 0xFFD60A, 0xFFC80A, 0xFFB90A, 0xFFAA0A, 0xFF9F0A, 0xFF8C1A,
                                 0xFF7A26, 0xFF6730, 0xFF5535, 0xFF453A};
    return C[i];
}

#define G_ROW0 18
#define G_ROWH 36
#define BAR_X  80

static void gauge_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(s_gauge, &c);
    px_begin(s_gauge);
    for (int r = 0; r < 2; r++) {
        int y = c.y1 + G_ROW0 + r * G_ROWH + 4;
        bool known = s_q_target[r] >= 0;
        int lit = known ? (int)ceilf(s_q_shown[r] / 5.0f - 0.01f) : 0;
        for (int i = 0; i < 20; i++) {
            int x = c.x1 + BAR_X + i * 12;
            uint32_t col = !known ? 0x17171B : i < lit ? seg_color(i) : 0x2A2A31;
            px_fill(layer, x, y, x + 9, y + 15, col, LV_OPA_COVER);
            if (i < lit) px_fill(layer, x, y, x + 9, y + 2, 0xFFFFFF, 70);   /* pixel shine */
        }
    }
}

static void fmt_reset(char *buf, size_t n, int64_t at)
{
    if (!at) {
        buf[0] = 0;
        return;
    }
    int64_t s = (at - claude_link_now_ms()) / 1000;
    if (s < 0) s = 0;
    if (s < 3600) snprintf(buf, n, "%dmin", (int)(s / 60));
    else if (s < 86400) snprintf(buf, n, "%dh%02d", (int)(s / 3600), (int)(s / 60 % 60));
    else snprintf(buf, n, "%dj %dh", (int)(s / 86400), (int)(s / 3600 % 24));
}

static void set_text(lv_obj_t *l, const char *t)
{
    if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t);
}

static void quota_update(uint32_t now, float dt)
{
    int tg[2] = {s_li.q5, s_li.q7};
    int64_t rs[2] = {s_li.reset5_ms, s_li.reset7_ms};
    for (int r = 0; r < 2; r++) {
        int old_lit = s_q_target[r] >= 0 ? (int)ceilf(s_q_shown[r] / 5.0f - 0.01f) : -1;
        bool known_changed = (tg[r] >= 0) != (s_q_target[r] >= 0);
        s_q_target[r] = tg[r];
        if (tg[r] >= 0) {
            float d = tg[r] - s_q_shown[r], st = 70 * dt;
            s_q_shown[r] = fabsf(d) <= st ? tg[r] : s_q_shown[r] + (d > 0 ? st : -st);
        }
        int lit = tg[r] >= 0 ? (int)ceilf(s_q_shown[r] / 5.0f - 0.01f) : -1;
        if (lit != old_lit || known_changed) {
            lv_area_t c, a;
            lv_obj_get_coords(s_gauge, &c);
            a.x1 = c.x1 + BAR_X;
            a.x2 = a.x1 + 240;
            a.y1 = c.y1 + G_ROW0 + r * G_ROWH + 4;
            a.y2 = a.y1 + 16;
            lv_obj_invalidate_area(s_gauge, &a);
        }
        char b[24];
        if (tg[r] < 0) snprintf(b, sizeof(b), "--");
        else snprintf(b, sizeof(b), "%d%%", (int)lroundf(s_q_shown[r]));
        set_text(s_q_pct[r], b);
        text_color(s_q_pct[r], tg[r] >= 90 ? C_RED : tg[r] >= 0 ? C_TEXT : C_TEXT3);
        fmt_reset(b, sizeof(b), tg[r] >= 0 ? rs[r] : 0);
        set_text(s_q_rst[r], b);
    }
}

/* ================================================================== status line */
static void status_update(uint32_t now)
{
    char b[120];
    int slot[CL_MAX_AGENTS], n_team = 0;
    lv_color_t col = C_TEXT2;
    if ((int32_t)(s_msg_until - lv_tick_get()) > 0) {
        snprintf(b, sizeof(b), "%s", s_msg);
        col = lv_color_hex(0xEFA184);
    } else if (s_mode == M_ESTOP) {
        snprintf(b, sizeof(b), "Arrêt d'urgence : tout est stoppé");
        col = C_RED;
    } else if (s_mode == M_LISTEN) {
        snprintf(b, sizeof(b), s_mic_latched ? "Micro ouvert : parle, touche pour envoyer" : "Micro ouvert : parle !");
        col = lv_color_hex(0x5EC8FF);
    } else if (s_mode == M_SWAP) {
        snprintf(b, sizeof(b), "Changement de modèle : %s", s_swap_name);
        col = lv_color_hex(0xEFA184);
    } else if ((s_mode == M_SPLIT || s_mode == M_SWARM || s_mode == M_MERGE) && (n_team = team_slots(slot))) {
        int r = (int)((now / 2800) % n_team), i = slot[r];
        snprintf(b, sizeof(b), "Équipe de %d · n°%d : %s", s_li.agents, r + 1,
                 s_li.agent[i].detail[0] ? s_li.agent[i].detail : "au travail");
        col = lv_color_hex(0x9DBBF7);
    } else if (!s_li.linked) {
        snprintf(b, sizeof(b), "PC non connecté");
        col = C_TEXT3;
    } else if (mode_active(s_mode) || s_mode == M_DONE) {
        const char *def = s_mode == M_THINK ? "Réfléchit…" : s_mode == M_SEARCH ? "Cherche sur le web…"
                        : s_mode == M_WAIT ? "Attend ta réponse" : s_mode == M_DONE ? "Terminé" : "Écrit du code…";
        snprintf(b, sizeof(b), "%s", s_li.detail[0] ? s_li.detail : def);
        if (s_mode == M_WAIT) col = lv_color_hex(0xFFD23F);
    } else if (s_li.sessions > 0) {
        snprintf(b, sizeof(b), "Prêt · %d session%s Claude Code", s_li.sessions, s_li.sessions > 1 ? "s" : "");
    } else {
        snprintf(b, sizeof(b), s_mode == M_SLEEP ? "Claw'd fait la sieste" : "Prêt · aucune session ouverte");
    }
    set_text(s_status, b);
    text_color(s_status, col);
}

/* ================================================================== model chip */
static const char *const EFFORT_NAME[] = {"", "low", "medium", "high", "xhigh", "max"};
static const uint32_t EFFORT_COL[] = {0x34343F, 0x30D158, 0x9DDF3C, 0xFFD60A, 0xFF9F0A, 0xFF453A};

/* effort as five rising steps */
static void pips_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(s_chip_pips, &c);
    px_begin(s_chip_pips);
    for (int i = 0; i < 5; i++) {
        int x = c.x1 + i * 11, h = 6 + i * 2;
        uint32_t col = s_chip_effort > 0 && i < s_chip_effort ? EFFORT_COL[s_chip_effort] : 0x34343F;
        px_fill(layer, x, c.y2 - h + 1, x + 7, c.y2, col, LV_OPA_COVER);
    }
}

static void show(lv_obj_t *o, bool on)
{
    if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
        if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

static void chip_set(const char *name, int effort, bool fast, bool anim)
{
    if (!s_chip) return;
    if (name != s_chip_model) snprintf(s_chip_model, sizeof(s_chip_model), "%s", name);
    if (effort < 0 || effort > 5) effort = 0;
    show(s_chip, name[0] || effort > 0);
    const fam_t *f = family(name);
    set_text(s_chip_name, name[0] ? name : "Claude");
    lv_obj_set_style_bg_color(s_chip_dot, lv_color_hex(f->c), 0);
    lv_obj_set_style_border_color(s_chip, lv_color_hex(f->c), 0);
    if (effort != s_chip_effort) {
        s_chip_effort = effort;
        lv_obj_invalidate(s_chip_pips);
    }
    set_text(s_chip_eff, EFFORT_NAME[effort]);
    show(s_chip_pips, effort > 0);
    show(s_chip_eff, effort > 0);
    show(s_chip_bolt, fast);
    if (anim) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_chip);
        lv_anim_set_exec_cb(&a, exec_ty);
        lv_anim_set_values(&a, -26, 0);
        lv_anim_set_duration(&a, 520);
        lv_anim_set_path_cb(&a, os_path_spring);
        lv_anim_start(&a);
    }
}

/* a new model without the scene (another session in focus, a team on stage, a cut-short scene) */
static void model_set(const char *name, bool toast)
{
    bool renamed = strcmp(name, s_chip_model) != 0;
    if (renamed) {
        make_palette(s_pal_cur, name);
        if (s_stage) lv_obj_invalidate(s_stage);   /* the palette changed in place */
        if (toast && s_chip_model[0] && name[0]) {
            char b[64];
            snprintf(b, sizeof(b), "Modèle : %s", name);
            status_msg(b, 3000);
            spawn(&SPR_SMOKE_0, s_x + CL_W / 2 - 13 * FX, FLOOR_Y - CL_H - 10, 0, -20, 0, 500, FX);
        }
    }
    chip_set(name, s_li.effort, s_li.fast, renamed);
}

/* the bridge reported the model / effort / fast mode of the session in focus */
static void model_changed(uint32_t now)
{
    const char *name = s_li.model;
    s_spd_target = s_li.fast ? FAST_SPD : 1.0f;
    bool team = s_mode == M_SPLIT || s_mode == M_SWARM || s_mode == M_MERGE;
    if (s_mode == M_SWAP) {
        /* the newcomer is on his way (or saying hello): he keeps his colours and name;
         * a later change follows him */
        bool same = s_swap_next_on && !strcmp(s_swap_next, name);
        s_swap_next_on = strcmp(name, s_swap_name) != 0 && name[0];
        if (s_swap_next_on) {
            s_swap_next_scene = same ? (s_swap_next_scene || s_li.model_swap) : s_li.model_swap;
            snprintf(s_swap_next, sizeof(s_swap_next), "%s", name);
        }
        if (s_sw_land) chip_set(s_chip_model, s_li.effort, s_li.fast, false);   /* effort, fast */
    } else if (s_swap_pending) {
        /* not started yet (emergency stop, microphone): aim it at the latest model, or drop it */
        if (!name[0] || !strcmp(name, s_chip_model)) {
            s_swap_pending = false;
            chip_set(s_chip_model, s_li.effort, s_li.fast, false);
        } else {
            snprintf(s_swap_name, sizeof(s_swap_name), "%s", name);
        }
    } else if (strcmp(name, s_chip_model) && name[0] && s_chip_model[0] && s_li.model_swap && !team) {
        snprintf(s_swap_name, sizeof(s_swap_name), "%s", name);
        if (s_mode == M_ESTOP || s_mode == M_LISTEN) s_swap_pending = true;
        else start_swap();
    } else {
        model_set(name, true);
    }
    if (s_li.fast && !s_fast_seen) {
        status_msg("Mode rapide : Claw'd passe la seconde !", 3200);
        sound(2349, 40);
        if (s_mode == M_IDLE || s_mode == M_THINK || s_mode == M_SEARCH || s_mode == M_TYPE) {
            static int last = -1;
            say(L_FAST[pick(N_OF(L_FAST), &last)], 2400);
        }
        for (int i = 0; i < 6; i++)
            spawn(&SPR_STREAK, s_x + rnd(-40, CL_W), FLOOR_Y - CL_H + rnd(0, CL_H), -rnd(140, 220), 0, 0, 320, FX);
    } else if (!s_li.fast && s_fast_seen) {
        status_msg("Mode rapide désactivé", 2500);
    }
    s_fast_seen = s_li.fast;
}

/* ================================================================== link */
static void mic_stop(void);
static void handle_link(uint32_t now)
{
    if (s_li.msg_seq != s_seen_msg) {
        s_seen_msg = s_li.msg_seq;
        status_msg(s_li.msg, 3500);
    }
    if (s_li.model_seq != s_seen_model) {
        s_seen_model = s_li.model_seq;
        model_changed(now);
    }
    /* sub-agents at work: the team takes the stage (after 1.5 s without, it merges back) */
    bool team = s_mode == M_SPLIT || s_mode == M_SWARM;
    if (swarm_wanted()) {
        s_swarm_off_since = 0;
        if (!team && s_mode != M_MERGE && s_mode != M_ESTOP && s_mode != M_LISTEN && s_mode != M_SWAP) {
            s_last_activity = now;
            set_mode(M_SPLIT);
            team = true;
        }
    } else if (team) {
        if (!s_swarm_off_since) s_swarm_off_since = now | 1;
        if ((int32_t)(now - s_swarm_off_since) > 1500 || !s_li.linked) set_mode(M_MERGE);
    }
    if (s_li.state_seq != s_seen_seq) {
        s_seen_seq = s_li.state_seq;
        s_last_activity = now;
        if (!team && s_mode != M_MERGE && s_mode != M_SWAP) {
            mode_t m = mode_for(s_li.state);
            if (s_mode == M_SLEEP || s_mode == M_HAPPY) set_mode(M_IDLE);
            if (!(s_mode == M_DONE && m == M_IDLE)) request_mode(m);   /* let the celebration finish */
        }
    } else if (!s_li.linked && mode_active(s_mode)) {
        request_mode(M_IDLE);
    }
    /* the bridge let go of push-to-talk by itself (safety timeout) */
    if (s_bridge_mic && !s_li.mic && s_mic_on) {
        s_mic_hw_hold = s_mic_touch_long = false;
        mic_stop();
    }
    s_bridge_mic = s_li.mic;
}

/* ================================================================== buttons */
static int s_mic_ring = -1;   /* outline width on screen, -1 = mic off */

static void buttons_update(uint32_t now)
{
    int w = s_mic_on ? 3 + (int)(5 * (0.5f + 0.5f * sinf(now * 0.012f))) : -1;
    if (w == s_mic_ring) return;
    if ((w < 0) != (s_mic_ring < 0)) {
        lv_obj_set_style_bg_color(s_btn_mic, s_mic_on ? C_RED : lv_color_hex(0x2C2C34), 0);
        lv_obj_set_style_outline_opa(s_btn_mic, LV_OPA_60, 0);
    }
    lv_obj_set_style_outline_width(s_btn_mic, w < 0 ? 0 : w, 0);
    s_mic_ring = w;
}

static bool require_link(void)
{
    if (s_li.linked) return true;
    status_msg("PC non connecté : lance le pont sur le PC", 3000);
    if (s_mode == M_IDLE || s_mode == M_SLEEP) {
        set_mode(M_HAPPY);
        bubble("Branche-moi au PC !", false);
    }
    return false;
}

static void launch_cb(lv_event_t *e)
{
    s_last_activity = now_ms();
    if (!require_link()) return;
    claude_link_send("launch");
    status_msg("Lancement de Claude Code…", 3000);
    if (s_mode == M_IDLE || s_mode == M_SLEEP || s_mode == M_HAPPY) {
        set_mode(M_HAPPY);
        bubble("C'est parti !", false);
    }
}

static void mic_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    s_last_activity = now_ms();
    if (c == LV_EVENT_PRESSED) {
        s_mic_touch_long = false;
    } else if (c == LV_EVENT_LONG_PRESSED) {
        if (!s_mic_on && require_link()) {
            s_mic_touch_long = true;
            mic_start(false);
        }
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        if (s_mic_touch_long) {
            s_mic_touch_long = false;
            mic_stop();
        }
    } else if (c == LV_EVENT_SHORT_CLICKED) {
        if (s_mic_on) mic_stop();
        else if (require_link()) mic_start(true);
    }
}

static void stop_cb(lv_event_t *e) { estop(); }

static void stage_click(lv_event_t *e)
{
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    lv_area_t c;
    lv_obj_get_coords(s_stage, &c);
    if (s_mode == M_SWARM) {
        /* a tapped mini shouts something */
        for (int i = 0; i < CL_MAX_AGENTS; i++) {
            const actor_t *m = &s_act[A_M0 + i];
            if (!s_mini[i].on || s_mini[i].dying || !m->d_on) continue;
            lv_area_t r = m->d_area;
            lv_area_move(&r, c.x1, c.y1);
            lv_area_increase(&r, 14, 14);
            if (area_has(&r, &p)) {
                s_last_activity = now_ms();
                shout(i);
                return;
            }
        }
        return;
    }
    const actor_t *a = &s_act[A_CLAWD];
    if (!a->d_on) return;
    lv_area_t r = a->d_area;
    lv_area_move(&r, c.x1, c.y1);
    lv_area_increase(&r, 24, 24);
    if (!area_has(&r, &p)) return;
    s_last_activity = now_ms();
    if (s_mode == M_ESTOP) {
        if (s_es_land && !s_es_recover) s_es_recover = now_ms();
    } else if (s_mode == M_IDLE || s_mode == M_SLEEP) {
        static int last = -1;
        set_mode(M_HAPPY);
        bubble(L_TICKLE[pick(N_OF(L_TICKLE), &last)], false);
        sound(1975, 30);
    } else {
        spawn(&SPR_SPARKLE, p.x - c.x1 - 10, p.y - c.y1 - 10, 0, -60, 0, 600, FX);
    }
}

static lv_obj_t *make_button(int cx, uint32_t color, uint32_t pressed, const px_sprite_t *icon)
{
    lv_obj_t *b = os_make_box(s_root);
    lv_obj_set_size(b, BTN_SZ, BTN_SZ);
    lv_obj_set_pos(b, cx - BTN_SZ / 2, BTN_Y);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(pressed), LV_STATE_PRESSED);
    lv_obj_set_style_outline_color(b, C_RED, 0);
    lv_obj_set_style_outline_pad(b, 4, 0);
    lv_obj_set_ext_click_area(b, 10);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *ic = px_icon_create(b, icon, FX, NULL);
    lv_obj_center(ic);
    return b;
}

/* ================================================================== tick */
static void tick(lv_timer_t *tm)
{
    clock_advance();
    uint32_t now = now_ms();
    float dt = clampf((now - s_last_tick) / 1000.0f, 0, 0.2f);
    s_last_tick = now;
    claude_link_get(&s_li);
    handle_link(now);

    /* everything but Claw'd and the particles is switched on by the current mode each frame */
    for (int i = A_CLAWD2; i < A_N; i++)
        if (i < A_P0 || i > A_PL) s_act[i].on = false;
    s_fl_on = false;
    s_bub_high = false;
    s_flags = 255;
    s_cpal = s_pal_cur;
    s_custom_pos = false;
    s_top = FLOOR_Y - CL_H;
    s_head_top = HEAD_UNSET;
    uint32_t t = now - s_t0;

    switch (s_mode) {
    case M_IDLE: update_idle(now, dt); break;
    case M_SLEEP: update_sleep(now); break;
    case M_THINK: update_think(now, t, dt); break;
    case M_SEARCH: update_search(now, t, dt); break;
    case M_MAGIC: update_magic(now, t); break;
    case M_TYPE: update_type(now, t); break;
    case M_UNMAGIC: update_unmagic(now, t); break;
    case M_WAIT: update_wait(now, t); break;
    case M_DONE: update_done(now, t); break;
    case M_LISTEN: update_listen(now, t); break;
    case M_HAPPY: update_happy(now, t); break;
    case M_ESTOP: update_estop(now, t); break;
    case M_SWAP: update_swap(now, t, dt); break;
    case M_SPLIT: update_split(now, t, dt); break;
    case M_SWARM: update_swarm(now, t, dt); break;
    case M_MERGE: update_merge(now, t); break;
    }

    if (!s_custom_pos) {
        int top = s_top + s_yoff;
        if (s_head_top == HEAD_UNSET) s_head_top = top;
        if (s_flags == 255) s_flags = face_flags();
        put(A_CLAWD, s_frame, (int)s_x, top, SC, s_flags);
        /* fast mode: speed lines behind him when he moves */
        float moved = s_x - s_prev_x;
        if (s_spd > 1.2f && fabsf(moved) > 0.3f && (int32_t)(now - s_next_streak) >= 0) {
            int dir = moved > 0 ? 1 : -1;
            s_next_streak = now + 90;
            spawn(&SPR_STREAK, dir > 0 ? s_x - 26 : s_x + CL_W + 6, top + rnd(8, CL_H - 12), -dir * 160, 0, 0, 260, FX);
        }
    }
    s_prev_x = s_x;
    s_act[A_CLAWD].pal = s_cpal;
    if (s_say_until && (int32_t)(now - s_say_until) >= 0) {
        s_say_until = 0;
        bubble_off();
    }
    particles_update(dt);
    bubble_place();
    actors_sync();
    quota_update(now, dt);
    status_update(now);
    buttons_update(now);

    bool awake = mode_active(s_mode) || s_mode == M_ESTOP || s_mode == M_LISTEN || s_mode == M_DONE || s_mic_on ||
                 s_mode == M_SWAP || s_mode == M_SPLIT || s_mode == M_SWARM || s_mode == M_MERGE;
    if (awake != s_awake) {
        s_awake = awake;
        os_keep_awake(awake);
    }
}

/* ================================================================== app */
static lv_obj_t *label_at(lv_obj_t *parent, const lv_font_t *f, lv_color_t col, int x, int y, int w,
                          lv_text_align_t align, const char *txt)
{
    lv_obj_t *l = os_label(parent, f, col, txt);
    lv_obj_set_pos(l, x, y);
    if (w) {
        lv_obj_set_width(l, w);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_CLIP);
    }
    lv_obj_set_style_text_align(l, align, 0);
    return l;
}

static void app_create(lv_obj_t *root)
{
    s_root = root;
    s_clock = s_real_last = lv_tick_get();
    s_clock_frac = 0;
    memset(s_act, 0, sizeof(s_act));
    memset(s_mini, 0, sizeof(s_mini));
    memset(s_part, 0, sizeof(s_part));
    for (int i = 0; i < PX_PALETTE_SIZE; i++) s_pal_white[i] = 0xFFFFFF;
    s_bub_on = false;
    s_mic_on = s_mic_latched = s_mic_hw_hold = s_mic_touch_long = false;
    s_awake = false;
    s_q_target[0] = s_q_target[1] = -1;
    s_q_shown[0] = s_q_shown[1] = 0;
    s_msg_until = lv_tick_get();
    lv_rand_set_seed(lv_tick_get() ^ 0x5eed);

    /* usage gauges */
    s_gauge = os_make_box(root);
    lv_obj_set_size(s_gauge, SCREEN_W, 92);
    lv_obj_add_event_cb(s_gauge, gauge_draw, LV_EVENT_DRAW_MAIN, NULL);
    static const char *const NAMES[] = {"5H", "SEM"};
    for (int r = 0; r < 2; r++) {
        int y = G_ROW0 + r * G_ROWH - 1;
        label_at(s_gauge, &font_s, C_TEXT2, 22, y, 0, LV_TEXT_ALIGN_LEFT, NAMES[r]);
        s_q_pct[r] = label_at(s_gauge, &font_s, C_TEXT3, 322, y, 64, LV_TEXT_ALIGN_RIGHT, "--");
        s_q_rst[r] = label_at(s_gauge, &font_s, C_TEXT3, 394, y, 82, LV_TEXT_ALIGN_LEFT, "");
    }

    /* model chip: name, effort steps, bolt in fast mode */
    s_chip = os_make_box(root);
    lv_obj_set_size(s_chip, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(s_chip, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_chip, lv_color_hex(0x16161B), 0);
    lv_obj_set_style_radius(s_chip, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_chip, 2, 0);
    lv_obj_set_style_pad_hor(s_chip, 14, 0);
    lv_obj_set_style_pad_ver(s_chip, 3, 0);
    lv_obj_set_style_pad_column(s_chip, 8, 0);
    lv_obj_set_flex_flow(s_chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(s_chip, LV_ALIGN_TOP_MID, 0, CHIP_Y);
    s_chip_dot = os_make_box(s_chip);
    lv_obj_set_size(s_chip_dot, 10, 10);
    lv_obj_set_style_bg_opa(s_chip_dot, LV_OPA_COVER, 0);
    s_chip_name = os_label(s_chip, &font_s, C_TEXT, "");
    s_chip_pips = os_make_box(s_chip);
    lv_obj_set_size(s_chip_pips, 52, 14);
    lv_obj_add_event_cb(s_chip_pips, pips_draw, LV_EVENT_DRAW_MAIN, NULL);
    s_chip_eff = os_label(s_chip, &font_s, C_TEXT2, "");
    s_chip_bolt = px_icon_create(s_chip, &SPR_BOLT, 3, NULL);
    lv_obj_add_flag(s_chip, LV_OBJ_FLAG_HIDDEN);
    s_chip_model[0] = 0;
    s_chip_effort = -1;

    /* stage */
    s_stage = os_make_box(root);
    lv_obj_set_size(s_stage, SCREEN_W, STAGE_H);
    lv_obj_add_flag(s_stage, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_stage, stage_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_stage, stage_click, LV_EVENT_CLICKED, NULL);

    s_status = os_label(root, &font_s, C_TEXT2, "");
    /* one line: DOTS only truncates when the height is fixed, an auto height wraps */
    lv_obj_set_size(s_status, 452, lv_font_get_line_height(&font_s));
    lv_obj_set_pos(s_status, 14, FLOOR_Y + 10);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(s_status, LV_TEXT_ALIGN_CENTER, 0);

    /* speech / thought bubble */
    s_bub = os_make_box(root);
    lv_obj_set_size(s_bub, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(s_bub, 16, 0);
    lv_obj_set_style_pad_top(s_bub, 10, 0);
    lv_obj_add_event_cb(s_bub, bubble_draw, LV_EVENT_DRAW_MAIN, NULL);
    s_bub_lbl = os_label(s_bub, &font_s, lv_color_hex(0x1A1A1F), "");
    lv_obj_set_style_max_width(s_bub_lbl, 372, 0);   /* most lines fit on one line */
    lv_obj_set_width(s_bub_lbl, LV_SIZE_CONTENT);
    lv_label_set_long_mode(s_bub_lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s_bub_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(s_bub, LV_OBJ_FLAG_HIDDEN);

    /* buttons */
    s_btn_launch = make_button(116, 0xD97757, 0xA9503A, &SPR_IC_TERM);
    lv_obj_add_event_cb(s_btn_launch, launch_cb, LV_EVENT_CLICKED, NULL);
    s_btn_mic = make_button(240, 0x2C2C34, 0x45454F, &SPR_IC_MIC);
    lv_obj_add_event_cb(s_btn_mic, mic_cb, LV_EVENT_ALL, NULL);
    s_btn_stop = make_button(364, 0xE5383B, 0x8E1518, &SPR_IC_HAND);
    lv_obj_set_style_border_width(s_btn_stop, 5, 0);
    lv_obj_set_style_border_color(s_btn_stop, lv_color_hex(0xFFD23F), 0);
    lv_obj_add_event_cb(s_btn_stop, stop_cb, LV_EVENT_CLICKED, NULL);

    /* emergency stop overlay + banner (on top of everything) */
    s_wave = os_make_box(root);
    lv_obj_set_size(s_wave, SCREEN_W, SCREEN_H);
    lv_obj_remove_flag(s_wave, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_wave, wave_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_flag(s_wave, LV_OBJ_FLAG_HIDDEN);

    s_banner = os_make_box(root);
    lv_obj_set_size(s_banner, 420, 96);
    lv_obj_set_pos(s_banner, 30, 100);
    lv_obj_set_style_radius(s_banner, 18, 0);
    lv_obj_set_style_bg_opa(s_banner, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_banner, lv_color_hex(0xC81E24), 0);
    lv_obj_set_style_border_width(s_banner, 4, 0);
    lv_obj_set_style_border_color(s_banner, lv_color_hex(0xFFD23F), 0);
    lv_obj_t *t1 = os_label(s_banner, &font_l, C_TEXT, "ARRÊT D'URGENCE");
    lv_obj_align(t1, LV_ALIGN_TOP_MID, 0, 10);
    lv_obj_t *t2 = os_label(s_banner, &font_s, lv_color_hex(0xFFD9D6), "Claude est stoppé");
    lv_obj_align(t2, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_add_flag(s_banner, LV_OBJ_FLAG_HIDDEN);

    /* start from what the bridge already told us */
    claude_link_get(&s_li);
    s_seen_seq = s_li.state_seq;
    s_seen_msg = s_li.msg_seq;
    s_bridge_mic = s_li.mic;
    s_mic_ring = -1;
    s_last_activity = s_last_tick = now_ms();
    s_x = (X_MIN + X_MAX) / 2;
    s_face = 1;
    s_next_blink = now_ms() + 1500;
    /* the model and fast mode as they are now, without the scenes */
    make_palette(s_pal_cur, s_li.model);
    s_seen_model = s_li.model_seq;
    s_fast_seen = s_li.fast;
    s_spd = s_spd_target = s_li.fast ? FAST_SPD : 1.0f;
    chip_set(s_li.model, s_li.effort, s_li.fast, false);
    s_swap_pending = false;
    s_swarm_off_since = 0;
    s_fl_on = s_fl_d_on = false;
    s_prev_x = s_x;
    s_next_streak = s_pause_until = s_shout_next = s_shout_until = now_ms();
    s_muse_next = now_ms() + 15000;
    s_say_until = 0;
    s_swap_next_on = false;
    s_mode = M_IDLE;
    resume();   /* code: the magic trick plays on arrival; sub-agents: the team */

    claude_link_set_viewer(true);
    claude_link_send("hello");
    s_timer = lv_timer_create(tick, 33, NULL);
    tick(s_timer);
}

static void app_destroy(void)
{
    if (s_mic_on) {
        audio_stream_stop();
        claude_link_send("mic up");
    }
    s_mic_on = false;
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
    lv_anim_delete(s_bub, NULL);
    lv_anim_delete(s_banner, NULL);
    lv_anim_delete(s_chip, NULL);
    claude_link_set_viewer(false);
    s_root = s_stage = s_gauge = s_status = s_bub = s_bub_lbl = s_wave = s_banner = NULL;
    s_chip = s_chip_dot = s_chip_name = s_chip_pips = s_chip_eff = s_chip_bolt = NULL;
}

static bool app_button(btn_id_t id, btn_ev_t ev, uint32_t held)
{
    s_last_activity = now_ms();
    if (id == BTN_BOOT) {
        if (ev == BTN_EV_LONG) {
            if (!s_mic_on && require_link()) {
                s_mic_hw_hold = true;
                mic_start(false);
            }
        } else if (ev == BTN_EV_UP) {
            if (s_mic_hw_hold) {
                s_mic_hw_hold = false;
                mic_stop();
            }
        } else if (ev == BTN_EV_CLICK) {
            if (s_mic_on) mic_stop();
            else if (require_link()) mic_start(true);
        }
        return true;
    }
    if (id == BTN_KEY) {
        if (ev == BTN_EV_CLICK) estop();
        else if (ev == BTN_EV_LONG) os_go_home();
        return true;
    }
    return false;
}

static lv_obj_t *icon_create(lv_obj_t *parent) { return px_icon_create(parent, &SPR_CL_STAND, 6, NULL); }

const os_app_t app_claude = {
    .name = "Claude",
    .icon = ICON_CUBE,
    .color_top = 0xF3EEE6,
    .color_bottom = 0xD9CFC0,
    .create = app_create,
    .destroy = app_destroy,
    .on_button = app_button,
    .icon_create = icon_create,
};
