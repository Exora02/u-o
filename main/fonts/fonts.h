#pragma once
#include "lvgl.h"

LV_FONT_DECLARE(font_s)     /* 22 px text + icons */
LV_FONT_DECLARE(font_m)     /* 28 px text + icons */
LV_FONT_DECLARE(font_l)     /* 38 px text + icons */
LV_FONT_DECLARE(font_clock) /* 112 px digits */
LV_FONT_DECLARE(font_icon)  /* 64 px icons */

/* Font Awesome 5 glyphs (UTF-8) available in every font above */
#define ICON_OK          "\xEF\x80\x8C" /* f00c */
#define ICON_CLOSE       "\xEF\x80\x8D" /* f00d */
#define ICON_POWER       "\xEF\x80\x91" /* f011 */
#define ICON_GEAR        "\xEF\x80\x93" /* f013 */
#define ICON_CLOCK       "\xEF\x80\x97" /* f017 */
#define ICON_VOL_OFF     "\xEF\x80\xA6" /* f026 */
#define ICON_VOL_LOW     "\xEF\x80\xA7" /* f027 */
#define ICON_VOL_HIGH    "\xEF\x80\xA8" /* f028 */
#define ICON_PLAY        "\xEF\x81\x8B" /* f04b */
#define ICON_PAUSE       "\xEF\x81\x8C" /* f04c */
#define ICON_STOP        "\xEF\x81\x8D" /* f04d */
#define ICON_LEFT        "\xEF\x81\x93" /* f053 */
#define ICON_RIGHT       "\xEF\x81\x94" /* f054 */
#define ICON_INFO        "\xEF\x81\x9A" /* f05a */
#define ICON_WARN        "\xEF\x81\xB1" /* f071 */
#define ICON_CALENDAR    "\xEF\x81\xB3" /* f073 */
#define ICON_UP          "\xEF\x81\xB7" /* f077 */
#define ICON_HAND        "\xEF\x82\xA6" /* f0a6 */
#define ICON_SAVE        "\xEF\x83\x87" /* f0c7 */
#define ICON_BOLT        "\xEF\x83\xA7" /* f0e7 */
#define ICON_SCREEN      "\xEF\x84\x88" /* f108 */
#define ICON_CIRCLE      "\xEF\x84\x91" /* f111 */
#define ICON_GAMEPAD     "\xEF\x84\x9B" /* f11b */
#define ICON_MIC         "\xEF\x84\xB0" /* f130 */
#define ICON_COMPASS     "\xEF\x85\x8E" /* f14e */
#define ICON_SUN         "\xEF\x86\x85" /* f185 */
#define ICON_MOON        "\xEF\x86\x86" /* f186 */
#define ICON_CUBE        "\xEF\x86\xB2" /* f1b2 */
#define ICON_SLIDERS     "\xEF\x87\x9E" /* f1de */
#define ICON_BAT_FULL    "\xEF\x89\x80" /* f240 */
#define ICON_BAT_3       "\xEF\x89\x81" /* f241 */
#define ICON_BAT_2       "\xEF\x89\x82" /* f242 */
#define ICON_BAT_1       "\xEF\x89\x83" /* f243 */
#define ICON_BAT_EMPTY   "\xEF\x89\x84" /* f244 */
#define ICON_POINTER     "\xEF\x89\x9A" /* f25a */
#define ICON_CHIP        "\xEF\x8B\x9B" /* f2db */
#define ICON_UNDO        "\xEF\x8B\xAA" /* f2ea */
#define ICON_SYNC        "\xEF\x8B\xB1" /* f2f1 */
#define ICON_SD          "\xEF\x9F\x82" /* f7c2 */
#define ICON_MUSIC       "\xEF\x80\x81" /* f001 */
