/*
 * Pixel-art sprites are stored as coloured rectangles (cells), so drawing one
 * is a few dozen LVGL fills at any integer scale: no bitmap in RAM, no scaling
 * artefacts, and flips / quarter turns are just coordinate swaps.
 */
#include "pixel.h"

static lv_opa_t s_obj_opa = LV_OPA_COVER;

void px_begin(lv_obj_t *obj) { s_obj_opa = lv_obj_get_style_opa_recursive(obj, LV_PART_MAIN); }

static inline lv_opa_t mix_opa(lv_opa_t o) { return s_obj_opa >= LV_OPA_MAX ? o : (lv_opa_t)((o * s_obj_opa) >> 8); }

static inline bool overlaps(const lv_area_t *a, const lv_area_t *b)
{
    return a->x1 <= b->x2 && b->x1 <= a->x2 && a->y1 <= b->y2 && b->y1 <= a->y2;
}

void px_size(const px_sprite_t *s, int scale, uint8_t flags, int32_t *w, int32_t *h)
{
    int32_t sw = s->w * scale, sh = s->h * scale;
    if (flags & PX_ROT90) {
        *w = sh;
        *h = sw;
    } else {
        *w = sw;
        *h = sh;
    }
}

void px_area(const px_sprite_t *s, int32_t x, int32_t y, int scale, uint8_t flags, lv_area_t *out)
{
    int32_t w, h;
    px_size(s, scale, flags, &w, &h);
    out->x1 = x;
    out->y1 = y;
    out->x2 = x + w - 1;
    out->y2 = y + h - 1;
}

void px_fill(lv_layer_t *layer, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t rgb, lv_opa_t opa)
{
    lv_area_t a = {x1, y1, x2, y2};
    opa = mix_opa(opa);
    if (opa <= LV_OPA_MIN || x2 < x1 || y2 < y1 || !overlaps(&a, &layer->_clip_area)) return;
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.color = lv_color_hex(rgb);
    d.opa = opa;
    lv_draw_fill(layer, &d, &a);
}

void px_draw(lv_layer_t *layer, const px_sprite_t *s, int32_t x, int32_t y, int scale, uint8_t flags,
             lv_opa_t opa, const uint32_t *pal)
{
    opa = mix_opa(opa);
    if (!s || opa <= LV_OPA_MIN || scale < 1) return;
    lv_area_t all;
    px_area(s, x, y, scale, flags, &all);
    const lv_area_t *clip = &layer->_clip_area;
    if (!overlaps(&all, clip)) return;

    const int W = s->w, H = s->h;
    const int OW = (flags & PX_ROT90) ? H : W;
    const int OH = (flags & PX_ROT90) ? W : H;
    if (!pal) pal = px_palette;

    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.opa = opa;
    for (int i = 0; i < s->n; i++) {
        const px_rect_t *r = &s->r[i];
        int rx = r->x, ry = r->y, rw = r->w, rh = r->h;
        if (flags & PX_ROT90) {
            int nx = H - ry - rh, ny = rx;
            rx = nx;
            ry = ny;
            int t = rw;
            rw = rh;
            rh = t;
        }
        if (flags & PX_FLIP_X) rx = OW - rx - rw;
        if (flags & PX_FLIP_Y) ry = OH - ry - rh;
        lv_area_t a = {x + rx * scale, y + ry * scale, x + (rx + rw) * scale - 1, y + (ry + rh) * scale - 1};
        if (!overlaps(&a, clip)) continue;
        d.color = lv_color_hex(pal[r->c]);
        lv_draw_fill(layer, &d, &a);
    }
}

/* ------------------------------------------------------------------ icon box */
typedef struct {
    const px_sprite_t *s;
    const uint32_t *pal;
    uint8_t scale;
} px_icon_t;

static void icon_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    const px_icon_t *ic = lv_event_get_user_data(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    int32_t w, h;
    px_size(ic->s, ic->scale, 0, &w, &h);
    int32_t x = c.x1 + (lv_area_get_width(&c) - w) / 2;
    int32_t y = c.y1 + (lv_area_get_height(&c) - h) / 2;
    px_begin(o);
    px_draw(lv_event_get_layer(e), ic->s, x, y, ic->scale, 0, LV_OPA_COVER, ic->pal);
}

static void icon_free(lv_event_t *e) { lv_free(lv_event_get_user_data(e)); }

lv_obj_t *px_icon_create(lv_obj_t *parent, const px_sprite_t *s, int scale, const uint32_t *pal)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o, s->w * scale, s->h * scale);
    px_icon_t *ic = lv_malloc(sizeof(px_icon_t));
    ic->s = s;
    ic->pal = pal;
    ic->scale = scale;
    lv_obj_add_event_cb(o, icon_draw, LV_EVENT_DRAW_MAIN, ic);
    lv_obj_add_event_cb(o, icon_free, LV_EVENT_DELETE, ic);
    return o;
}
