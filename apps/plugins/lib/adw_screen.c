/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The Adwaitapod look for the Y2's own plugin screens: see adw_screen.h.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#include "plugin.h"
#include "adw_screen.h"

const struct adw_rgb ADW_BG    = { 0x29, 0x28, 0x29 };
const struct adw_rgb ADW_BLUE  = { 0x35, 0x84, 0xe4 };
const struct adw_rgb ADW_GREEN = { 0x26, 0xa2, 0x69 };
const struct adw_rgb ADW_RED   = { 0xc0, 0x1c, 0x28 };
const struct adw_rgb ADW_IDLE  = { 0x3d, 0x3c, 0x3d };

struct adw_fonts adw_font = { FONT_UI, FONT_UI, FONT_UI };

static int load_font(const char *name)
{
    char path[MAX_PATH];
    rb->snprintf(path, sizeof path, FONT_DIR "/%s", name);
    int id = rb->font_load(path);
    return id >= 0 ? id : FONT_UI;
}

static void unload_font(int id)
{
    if (id != FONT_UI && id != FONT_SYSFIXED)
        rb->font_unload(id);
}

void adw_begin(void)
{
    adw_font.big  = load_font("99-Cantarell-Light.fnt");
    adw_font.bold = load_font("30-Cantarell-Bold.fnt");
    adw_font.text = load_font("27-Cantarell-Regular.fnt");
    FOR_NB_SCREENS(i)
        rb->viewportmanager_theme_enable(i, false, NULL);
}

void adw_end(void)
{
    FOR_NB_SCREENS(i)
        rb->viewportmanager_theme_enable(i, true, NULL);
    unload_font(adw_font.big);
    unload_font(adw_font.bold);
    unload_font(adw_font.text);
    adw_font.big = adw_font.bold = adw_font.text = FONT_UI;
    rb->lcd_setfont(FONT_UI);
}

int adw_text_width(const char *s, int font)
{
    int w, h;
    rb->font_getstringsize(s, &w, &h, font);
    return w;
}

void adw_text(int x, int y, const char *s, int font, unsigned color)
{
    rb->lcd_setfont(font);
    rb->lcd_set_foreground(color);
    rb->lcd_putsxy(x, y, s);
}

void adw_text_centered(int cx, int y, const char *s, int font, unsigned color)
{
    adw_text(cx - adw_text_width(s, font) / 2, y, s, font, color);
}

void adw_clear(void)
{
    char buf[16];
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_set_background(ADW_PACK(ADW_BG));
    rb->lcd_clear_display();
    rb->lcd_set_drawmode(DRMODE_FG);
    /* the battery percentage: green charging, red at 15% or less */
    int bl = rb->battery_level();
    bool charging = false;
#if CONFIG_CHARGING
    charging = rb->charging_state();
#endif
    rb->snprintf(buf, sizeof buf, "%d%%", bl);
    adw_text(475 - adw_text_width(buf, adw_font.text), 4, buf, adw_font.text,
             charging ? LCD_RGBPACK(0x8f, 0xf0, 0xa4)
             : bl <= 15 ? LCD_RGBPACK(0xf6, 0x61, 0x51) : ADW_WHITE);
}

static unsigned blend(struct adw_rgb a, struct adw_rgb b, int alpha)
{
    /* alpha: 0..16 of a */
    return LCD_RGBPACK((a.r * alpha + b.r * (16 - alpha)) / 16,
                       (a.g * alpha + b.g * (16 - alpha)) / 16,
                       (a.b * alpha + b.b * (16 - alpha)) / 16);
}

void adw_round_rect(int x, int y, int w, int h, int r, struct adw_rgb c)
{
    rb->lcd_set_foreground(ADW_PACK(c));
    rb->lcd_fillrect(x + r, y, w - 2 * r, h);
    rb->lcd_fillrect(x, y + r, r, h - 2 * r);
    rb->lcd_fillrect(x + w - r, y + r, r, h - 2 * r);
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++)
        {
            /* coverage of pixel (i, j) of the top left corner, 4x4 samples */
            int a = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++)
                {
                    int dx = r * 8 - (i * 8 + sx * 2 + 1);
                    int dy = r * 8 - (j * 8 + sy * 2 + 1);
                    if (dx * dx + dy * dy <= r * r * 64)
                        a++;
                }
            if (!a)
                continue;
            rb->lcd_set_foreground(blend(c, ADW_BG, a));
            rb->lcd_drawpixel(x + i, y + j);
            rb->lcd_drawpixel(x + w - 1 - i, y + j);
            rb->lcd_drawpixel(x + i, y + h - 1 - j);
            rb->lcd_drawpixel(x + w - 1 - i, y + h - 1 - j);
        }
}

double adw_db(double x)
{
    /* ln(x): x = m * 2^e, then the atanh series */
    static const double LN2 = 0.69314718055994530942;
    int e = 0;
    while (x > 1.4142135623730951) { x *= 0.5; e++; }
    while (x < 0.7071067811865476) { x *= 2.0; e--; }
    double y = (x - 1.0) / (x + 1.0), y2 = y * y, term = y, sum = 0.0;
    for (int k = 1; k < 40; k += 2)
    {
        sum += term / k;
        term *= y2;
    }
    return (2.0 * sum + e * LN2) * 8.6858896380650365530;   /* 20/ln 10 */
}
