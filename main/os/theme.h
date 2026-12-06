#pragma once
#include "lvgl.h"
#include "fonts.h"

/* Pure black background: AMOLED pixels are off = minimum power */
#define C_BG          lv_color_hex(0x000000)
#define C_CARD        lv_color_hex(0x1C1C1E)
#define C_CARD_PRESS  lv_color_hex(0x2C2C2E)
#define C_SEP         lv_color_hex(0x2E2E32)
#define C_TEXT        lv_color_hex(0xFFFFFF)
#define C_TEXT2       lv_color_hex(0x8E8E93)
#define C_TEXT3       lv_color_hex(0x5A5A60)

#define C_BLUE        lv_color_hex(0x0A84FF)
#define C_GREEN       lv_color_hex(0x30D158)
#define C_RED         lv_color_hex(0xFF453A)
#define C_ORANGE      lv_color_hex(0xFF9F0A)
#define C_YELLOW      lv_color_hex(0xFFD60A)
#define C_PURPLE      lv_color_hex(0xBF5AF2)
#define C_PINK        lv_color_hex(0xFF375F)
#define C_TEAL        lv_color_hex(0x40C8E0)
#define C_INDIGO      lv_color_hex(0x5E5CE6)
#define C_GREY        lv_color_hex(0x8E8E93)
#define C_MINT        lv_color_hex(0x63E6BE)

#define SCREEN_W 480
#define SCREEN_H 480
