/* Pixel-art sprite renderer: draws a px_sprite_t (tools/claude_sprites.py) as LVGL fills */
#pragma once
#include "lvgl.h"
#include "claude_sprites.h"

enum {
    PX_FLIP_X = 1,   /* mirror horizontally (sprites face right) */
    PX_FLIP_Y = 2,   /* upside down */
    PX_ROT90  = 4,   /* quarter turn clockwise (applied before the flips) */
};

/* Call first in a draw callback: px_draw / px_fill then follow the object's
   (inherited) opacity, e.g. while the OS fades an app in or out. */
void px_begin(lv_obj_t *obj);

/* On-screen size of a sprite once scaled / rotated */
void px_size(const px_sprite_t *s, int scale, uint8_t flags, int32_t *w, int32_t *h);
void px_area(const px_sprite_t *s, int32_t x, int32_t y, int scale, uint8_t flags, lv_area_t *out);

/* Draw with the top-left corner at (x, y), absolute coordinates.
   pal: optional replacement palette (PX_PALETTE_SIZE entries), NULL = default. */
void px_draw(lv_layer_t *layer, const px_sprite_t *s, int32_t x, int32_t y, int scale, uint8_t flags,
             lv_opa_t opa, const uint32_t *pal);

/* Filled rectangle helper (absolute coordinates, clipped to the layer) */
void px_fill(lv_layer_t *layer, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t rgb, lv_opa_t opa);

/* A box whose content is one sprite, centred (icons) */
lv_obj_t *px_icon_create(lv_obj_t *parent, const px_sprite_t *s, int scale, const uint32_t *pal);
