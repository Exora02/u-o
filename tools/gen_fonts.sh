#!/usr/bin/env bash
# Regenerates the LVGL fonts in main/fonts/ (French accents + Font Awesome icons).
# Requires node and lv_font_conv:  npm i -g lv_font_conv   (or set LVFC to its path)
set -e
cd "$(dirname "$0")/.."
LVFC=${LVFC:-lv_font_conv}
TXT=tools/fonts/Montserrat-Medium.ttf
FA=tools/fonts/FontAwesome5-Solid+Brands+Regular.woff
OUT=main/fonts

# Latin-1 (French accents) + typographic punctuation
LATIN="0x20-0x7E,0xA0-0xFF,0x2013,0x2014,0x2019,0x201C,0x201D,0x2022,0x2026,0x20AC"
# Font Awesome glyphs used by the UI (see fonts.h)
ICONS="0xF00C,0xF00D,0xF011,0xF013,0xF017,0xF026,0xF027,0xF028,0xF04B,0xF04C,0xF04D,0xF053,0xF054,0xF05A,0xF071,0xF073,0xF077,0xF0A6,0xF0C7,0xF0E7,0xF108,0xF111,0xF11B,0xF130,0xF14E,0xF185,0xF186,0xF1B2,0xF1DE,0xF240,0xF241,0xF242,0xF243,0xF244,0xF25A,0xF2DB,0xF2EA,0xF2F1,0xF7C2,0xF001"

gen() { # name size bpp
  $LVFC --no-compress --no-prefilter --bpp "$3" --size "$2" --format lvgl --lv-include lvgl.h \
    --font "$TXT" -r "$LATIN" --font "$FA" -r "$ICONS" -o "$OUT/$1.c"
}
gen font_s 22 4
gen font_m 28 4
gen font_l 38 4

# Big clock digits
$LVFC --no-compress --no-prefilter --bpp 4 --size 112 --format lvgl --lv-include lvgl.h \
  --font "$TXT" -r "0x30-0x3A,0x20" -o "$OUT/font_clock.c"

# App icons
$LVFC --no-compress --no-prefilter --bpp 4 --size 64 --format lvgl --lv-include lvgl.h \
  --font "$FA" -r "$ICONS" -o "$OUT/font_icon.c"
echo "fonts generated"
