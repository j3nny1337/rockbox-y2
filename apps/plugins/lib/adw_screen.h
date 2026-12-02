/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The Adwaitapod look for the Y2's own plugin screens (tuner, recorder),
 * laid out like the theme's FM radio screen at 480x360: a rounded tile on
 * the left, four lines and a meter on the right, a bar along the bottom.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#ifndef ADW_SCREEN_H
#define ADW_SCREEN_H

#include "plugin.h"

/* colours as r, g, b (the theme's) */
struct adw_rgb { unsigned char r, g, b; };
extern const struct adw_rgb ADW_BG, ADW_BLUE, ADW_GREEN, ADW_RED, ADW_IDLE;
#define ADW_PACK(c)   LCD_RGBPACK((c).r, (c).g, (c).b)
#define ADW_WHITE     LCD_RGBPACK(0xff, 0xff, 0xff)
#define ADW_SOFT      LCD_RGBPACK(0xe2, 0xe0, 0xe2)
#define ADW_DIM       LCD_RGBPACK(0xbd, 0xba, 0xbd)
#define ADW_TILE_TEXT LCD_RGBPACK(0xd7, 0xe4, 0xf7)
#define ADW_LINE      LCD_RGBPACK(0x4a, 0x49, 0x4a)

/* the layout (the FM screen's) */
#define ADW_TILE_X     15
#define ADW_TILE_Y     30
#define ADW_TILE_SIZE  240
#define ADW_RIGHT_X    267
#define ADW_LINE1_Y    49     /* bold: the screen's name */
#define ADW_LINE2_Y    93
#define ADW_LINE3_Y    132
#define ADW_LINE4_Y    168
#define ADW_METER_Y    210
#define ADW_METER_W    198
#define ADW_BAR_Y      298    /* the bottom bar's line */

struct adw_fonts { int big, bold, text; };
extern struct adw_fonts adw_font;

/* load the theme's fonts (99 Light, 30 Bold, 27 Regular), hide the status
 * bar; adw_end() undoes both */
void adw_begin(void);
void adw_end(void);

/* a clear screen with the battery percentage, like the theme's */
void adw_clear(void);

/* a filled rounded rectangle on the background, corners anti-aliased */
void adw_round_rect(int x, int y, int w, int h, int r, struct adw_rgb c);

int  adw_text_width(const char *s, int font);
void adw_text(int x, int y, const char *s, int font, unsigned color);
void adw_text_centered(int cx, int y, const char *s, int font, unsigned color);

/* 20 * log10(x) without libm (x > 0) */
double adw_db(double x);

#endif
