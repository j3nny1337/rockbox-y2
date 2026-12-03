/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Guitar tuner (rockbox-player, Innioasis Y2).
 *
 * Listens through the microphone (HAVE_APP_MIC), finds the pitch with the
 * YIN method and shows the nearest string of the chosen tuning (or, in
 * Chromatic, the nearest note) and how many cents off it is. Laid out like
 * the Adwaitapod FM radio screen: a rounded tile with the note in the big
 * light font, details on the right, the strings along the bottom bar.
 *
 *   Scroll wheel   tuning (Standard, Drop D, ... Chromatic)
 *   Prev / Next    reference pitch A4 (430-450 Hz)
 *   Menu           exit
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#include "plugin.h"
#include "lib/helper.h"
#include "lib/configfile.h"
#include "lib/adw_screen.h"

#if LCD_WIDTH != 480 || LCD_HEIGHT != 360
#error "tuner: laid out for the Y2's 480x360 screen"
#endif

/* ---------------------------------------------------------------- tunings */

#define STRINGS 6
struct tuning {
    const char *name;
    signed char midi[STRINGS];          /* low string first; 0 = chromatic */
    const char *label[STRINGS];         /* how players name them */
};

static const struct tuning tunings[] = {
    { "Standard",        { 40, 45, 50, 55, 59, 64 },
                         { "E", "A", "D", "G", "B", "E" } },
    { "Drop D",          { 38, 45, 50, 55, 59, 64 },
                         { "D", "A", "D", "G", "B", "E" } },
    { "Half step down",  { 39, 44, 49, 54, 58, 63 },
                         { "Eb", "Ab", "Db", "Gb", "Bb", "Eb" } },
    { "DADGAD",          { 38, 45, 50, 55, 57, 62 },
                         { "D", "A", "D", "G", "A", "D" } },
    { "Open G",          { 38, 43, 50, 55, 59, 62 },
                         { "D", "G", "D", "G", "B", "D" } },
    { "Open D",          { 38, 45, 50, 54, 57, 62 },
                         { "D", "A", "D", "F#", "A", "D" } },
    { "Drop C",          { 36, 43, 48, 53, 57, 62 },
                         { "C", "G", "C", "F", "A", "D" } },
    { "Chromatic",       { 0 }, { NULL } },
};
#define NTUNINGS ((int)(sizeof(tunings) / sizeof(tunings[0])))
#define CHROMATIC(t) ((t)->midi[0] == 0)

static const char *const note_names[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

/* ---------------------------------------------------------------- settings */

static int tuning_idx = 0;
static int a4 = 440;

#define CFG_FILE    "tuner.cfg"
#define CFG_VERSION 1
static struct configdata config[] = {
    { TYPE_INT, 0, NTUNINGS - 1, { .int_p = &tuning_idx }, "tuning", NULL },
    { TYPE_INT, 430, 450,        { .int_p = &a4 },         "a4", NULL },
};

/* ------------------------------------------------------------ pitch (YIN) */

#define RATE      16000
#define MIN_HZ    55        /* below Drop C's low C (65 Hz) */
#define MAX_HZ    1100      /* the high e's harmonics stay below */
#define TAU_MIN   (RATE / MAX_HZ)
#define TAU_MAX   (RATE / MIN_HZ)
#define WIN       1024      /* integration window (64 ms) */
#define NEED      (WIN + TAU_MAX + 2)
#define HOP       512       /* a new estimate every 32 ms */
#define YIN_THRESHOLD 0.15f

static int16_t ring[2048];  /* the latest samples, oldest first */
static float frame[NEED];
static float diff[TAU_MAX + 2];

static double cents_between(double f, double ref)
{
    /* 1200 * log2(f / ref) = 60 * (20 * log10(f / ref)) / log10(2) / 20 */
    return adw_db(f / ref) * (1200.0 / 6.0205999132796239);
}

static double note_hz(int midi)
{
    /* a4 * 2^((midi - 69) / 12) */
    static const double SEMI = 1.0594630943592952646;
    double f = a4;
    for (int n = midi - 69; n > 0; n--) f *= SEMI;
    for (int n = midi - 69; n < 0; n++) f /= SEMI;
    return f;
}

/* Returns the pitch in Hz, or 0 when there is no clear one. *level gets the
 * window's mean square. */
static float yin(const int16_t *x, float *level)
{
    float mean = 0;
    for (int i = 0; i < NEED; i++)
        mean += x[i];
    mean /= NEED;
    float ms = 0;
    for (int i = 0; i < NEED; i++)
    {
        frame[i] = x[i] - mean;
        if (i < WIN)
            ms += frame[i] * frame[i];
    }
    *level = ms / WIN;

    /* difference function and its cumulative mean normalised form */
    float running = 0;
    diff[0] = 1.0f;
    for (int tau = 1; tau <= TAU_MAX; tau++)
    {
        float d = 0;
        const float *a = frame, *b = frame + tau;
        for (int j = 0; j < WIN; j++)
        {
            float t = a[j] - b[j];
            d += t * t;
        }
        running += d;
        diff[tau] = running > 0 ? d * tau / running : 1.0f;
    }

    int best = -1;
    for (int tau = TAU_MIN; tau < TAU_MAX; tau++)
    {
        if (diff[tau] < YIN_THRESHOLD)
        {
            while (tau + 1 < TAU_MAX && diff[tau + 1] < diff[tau])
                tau++;
            best = tau;
            break;
        }
    }
    if (best < 0)
        return 0;

    /* parabolic interpolation around the minimum */
    float s0 = diff[best - 1], s1 = diff[best], s2 = diff[best + 1];
    float den = s0 + s2 - 2 * s1;
    float shift = den != 0 ? 0.5f * (s0 - s2) / den : 0;
    if (shift > 1 || shift < -1)
        shift = 0;
    return (float)RATE / (best + shift);
}

/* ------------------------------------------------------------------ state */

struct reading {
    bool  have;         /* a pitch is showing (or held after the note died) */
    float hz;
    int   midi;         /* the target: a string's note, or the nearest note */
    int   string;       /* 0..5 low to high, -1 in Chromatic */
    float cents;        /* off the target, smoothed */
};

static struct reading shown;
static float history[5];        /* recent estimates (Hz) */
static int nhistory;
static long last_heard;         /* current_tick of the last clear pitch */
static float noise_floor = 0;   /* mean square of the quiet room */
static float needle;            /* the meter's position, eased */

#define HOLD_TICKS (HZ * 3 / 2)

static float median(const float *v, int n)
{
    float s[5];
    for (int i = 0; i < n; i++)
    {
        int j = i;
        while (j > 0 && s[j - 1] > v[i]) { s[j] = s[j - 1]; j--; }
        s[j] = v[i];
    }
    return s[n / 2];
}

static void new_pitch(float raw_hz)
{
    const struct tuning *t = &tunings[tuning_idx];

    /* smooth the frequency (the median of the last few estimates). A jump
       of more than half a semitone is a new note once it's heard twice in a
       row; a single one is a stray estimate (a click, a dropout) */
    static int strays;
    if (shown.have && nhistory > 0)
    {
        double jump = cents_between(raw_hz, median(history, nhistory));
        if (jump > 50 || jump < -50)
        {
            last_heard = *rb->current_tick;
            if (++strays < 2)
                return;
            nhistory = 0;
        }
    }
    strays = 0;
    if (nhistory == 5)
        memmove(history, history + 1, 4 * sizeof(float));
    else
        nhistory++;
    history[nhistory - 1] = raw_hz;
    float hz = median(history, nhistory);

    int midi, string = -1;
    if (CHROMATIC(t))
    {
        double c = cents_between(hz, note_hz(69));
        midi = 69 + (int)(c >= 0 ? (c + 50) / 100 : (c - 50) / 100);
    }
    else
    {
        double bestd = 1e9;
        for (int s = 0; s < STRINGS; s++)
        {
            double d = cents_between(hz, note_hz(t->midi[s]));
            if (d < 0) d = -d;
            if (d < bestd) { bestd = d; string = s; }
        }
        midi = t->midi[string];
    }

    shown.have = true;
    shown.hz = hz;
    shown.midi = midi;
    shown.string = string;
    shown.cents = (float)cents_between(hz, note_hz(midi));
    last_heard = *rb->current_tick;
}

/* ------------------------------------------------------------- drawing */

#define IN_TUNE_CENTS 5

static void draw(void)
{
    const struct tuning *t = &tunings[tuning_idx];
    bool live = shown.have;
    bool in_tune = live && shown.cents > -IN_TUNE_CENTS
                        && shown.cents < IN_TUNE_CENTS;
    struct adw_rgb tile = !live ? ADW_IDLE : in_tune ? ADW_GREEN : ADW_BLUE;
    const struct adw_fonts *f = &adw_font;
    char buf[48];

    adw_clear();

    /* the tile: the note */
    adw_round_rect(ADW_TILE_X, ADW_TILE_Y, ADW_TILE_SIZE, ADW_TILE_SIZE, 18, tile);
    if (live)
    {
        const char *name = t->label[0] && shown.string >= 0
                         ? t->label[shown.string] : note_names[shown.midi % 12];
        char letter[2] = { name[0], 0 };
        const char *acc = name[1] == '#' ? "#" : name[1] == 'b' ? "b" : "";
        int octave = shown.midi / 12 - 1;
        int lw = adw_text_width(letter, f->big);
        int aw = *acc ? adw_text_width(acc, f->bold) + 4 : 0;
        int x = 135 - (lw + aw) / 2;
        adw_text(x, 72, letter, f->big, ADW_WHITE);
        if (*acc)
            adw_text(x + lw + 4, 88, acc, f->bold, ADW_WHITE);
        rb->snprintf(buf, sizeof buf, "%d", octave);
        adw_text(x + lw + 4, 144, buf, f->text, ADW_TILE_TEXT);
        int whole = (int)(shown.hz * 10 + 0.5f);
        rb->snprintf(buf, sizeof buf, "%d.%d Hz", whole / 10, whole % 10);
        adw_text_centered(135, 208, buf, f->text, ADW_TILE_TEXT);
    }
    else
        adw_text_centered(135, 118, "-", f->big, ADW_DIM);

    /* the right: what, how far off, which string */
    adw_text(ADW_RIGHT_X, ADW_LINE1_Y, "Tuner", f->bold, ADW_WHITE);
    adw_text(ADW_RIGHT_X, ADW_LINE2_Y, t->name, f->text, ADW_WHITE);
    if (!live)
        rb->strlcpy(buf, "Play a string", sizeof buf);
    else if (in_tune)
        rb->strlcpy(buf, "In tune", sizeof buf);
    else
        rb->snprintf(buf, sizeof buf, "%d cents %s",
                     (int)(shown.cents < 0 ? -shown.cents + 0.5f
                                           : shown.cents + 0.5f),
                     shown.cents < 0 ? "flat" : "sharp");
    adw_text(ADW_RIGHT_X, ADW_LINE3_Y, buf, f->text, ADW_SOFT);
    if (live && shown.string >= 0)
        rb->snprintf(buf, sizeof buf, "String %d", STRINGS - shown.string);
    else
        rb->snprintf(buf, sizeof buf, "A4 = %d Hz", a4);
    adw_text(ADW_RIGHT_X, ADW_LINE4_Y, buf, f->text, ADW_DIM);

    /* the meter: -50..+50 cents, the needle eased towards the reading */
    {
        const int my = ADW_METER_Y, mw = ADW_METER_W, mh = 44,
                  cx = ADW_RIGHT_X + mw / 2;
        for (int c = -50; c <= 50; c += 10)
        {
            int x = cx + c * (mw / 2 - 4) / 50;
            int len = c == 0 ? mh : (c % 50 == 0 ? mh * 2 / 3 : mh / 3);
            rb->lcd_set_foreground(c == 0 ? ADW_SOFT : ADW_LINE);
            rb->lcd_fillrect(x - (c == 0 ? 1 : 0), my + (mh - len) / 2,
                             c == 0 ? 3 : 2, len);
        }
        if (live)
        {
            float c = needle;
            if (c > 50) c = 50;
            if (c < -50) c = -50;
            int x = cx + (int)(c * (mw / 2 - 4) / 50);
            adw_round_rect(x - 6, my - 4, 12, mh + 8, 6,
                           in_tune ? ADW_GREEN : ADW_BLUE);
        }
    }

    /* the bottom bar: the strings, low to high */
    rb->lcd_set_foreground(ADW_LINE);
    rb->lcd_hline(0, LCD_WIDTH - 1, ADW_BAR_Y);
    if (CHROMATIC(t))
    {
        rb->snprintf(buf, sizeof buf, "Any note  ·  A4 = %d Hz", a4);
        adw_text_centered(240, 314, buf, f->text, ADW_DIM);
    }
    else
    {
        const int cw = 66, gap = 11, x0 = (LCD_WIDTH - 6 * cw - 5 * gap) / 2;
        for (int s = 0; s < STRINGS; s++)
        {
            int x = x0 + s * (cw + gap);
            bool on = live && shown.string == s;
            adw_round_rect(x, 308, cw, 40, 8, on ? tile : ADW_IDLE);
            adw_text_centered(x + cw / 2, 311, t->label[s], f->text,
                              on ? ADW_WHITE : ADW_DIM);
        }
    }
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_update();
}

/* ------------------------------------------------------------------ main */

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    enum plugin_status ret = PLUGIN_OK;

    configfile_load(CFG_FILE, config, ARRAYLEN(config), CFG_VERSION);
    if (tuning_idx < 0 || tuning_idx >= NTUNINGS) tuning_idx = 0;
    if (a4 < 430 || a4 > 450) a4 = 440;

    int mic = rb->app_mic_open(RATE);
    if (mic < 0)
    {
        rb->splash(HZ * 3, "The microphone isn't available "
                           "(the Rockbox microphone helper is missing)");
        return PLUGIN_ERROR;
    }

    /* music would only get in the way: pause it, resume it on the way out */
    bool resume = (rb->audio_status() & (AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE))
                  == AUDIO_STATUS_PLAY;
    if (resume)
        rb->audio_pause();

    adw_begin();
    backlight_ignore_timeout();
#if (CONFIG_PLATFORM & PLATFORM_ANDROID)
    rb->keep_screen_on(true);       /* Android owns the screen timeout */
#endif

    int fill = 0, since = 0;
    long next_draw = 0;
    bool dirty = true;
    draw();

    while (true)
    {
        int16_t chunk[HOP];
        int n = rb->app_mic_read(mic, chunk, HOP, 20);
        if (n < 0)
        {
            rb->splash(HZ * 2, "The microphone stopped");
            ret = PLUGIN_ERROR;
            break;
        }
        if (n > 0)
        {
            int keep = (int)ARRAYLEN(ring) - n;
            memmove(ring, ring + n, keep * sizeof(int16_t));
            memcpy(ring + keep, chunk, n * sizeof(int16_t));
            fill = MIN(fill + n, (int)ARRAYLEN(ring));
            since += n;
        }
        if (fill >= NEED && since >= HOP)
        {
            since = 0;
            float level;
            float hz = yin(ring + ARRAYLEN(ring) - NEED, &level);
            /* the room's noise, learnt from frames without a pitch: down
               at once, up slowly (a held note never raises it) */
            if (noise_floor == 0)
                noise_floor = MIN(level, 2500.0f);
            else if (level < noise_floor)
                noise_floor = level;
            else if (hz == 0)
                noise_floor += (level - noise_floor) * 0.01f;
            float gate = noise_floor * 6.0f;     /* ~8 dB above the room */
            if (gate < 1600.0f)                  /* rms 40 */
                gate = 1600.0f;
            if (hz > 0 && level > gate)
            {
                new_pitch(hz);
                dirty = true;
            }
            else if (shown.have
                     && TIME_AFTER(*rb->current_tick, last_heard + HOLD_TICKS))
            {
                shown.have = false;
                nhistory = 0;
                dirty = true;
            }
        }

        /* the needle eases towards the reading */
        if (shown.have)
        {
            float d = shown.cents - needle;
            if (d > 0.2f || d < -0.2f)
            {
                needle += d * 0.35f;
                dirty = true;
            }
        }

        long btn = rb->button_get(false);
        if (btn == BUTTON_REDRAW)
        {
            /* the screen came back (a new, black surface): draw it all */
            dirty = true;
            next_draw = 0;
        }
        else if (btn != BUTTON_NONE && !(btn & BUTTON_REL))
        {
            switch (btn & ~BUTTON_REPEAT)
            {
                case BUTTON_DPAD_DOWN:
                    if (btn & BUTTON_REPEAT) break;
                    tuning_idx = (tuning_idx + 1) % NTUNINGS;
                    shown.have = false; nhistory = 0; dirty = true;
                    break;
                case BUTTON_DPAD_UP:
                    if (btn & BUTTON_REPEAT) break;
                    tuning_idx = (tuning_idx + NTUNINGS - 1) % NTUNINGS;
                    shown.have = false; nhistory = 0; dirty = true;
                    break;
                case BUTTON_DPAD_RIGHT:
                    if (a4 < 450) { a4++; nhistory = 0; dirty = true; }
                    break;
                case BUTTON_DPAD_LEFT:
                    if (a4 > 430) { a4--; nhistory = 0; dirty = true; }
                    break;
                case BUTTON_BACK:
                case BUTTON_MENU:
                    goto done;
                default:
                    if (rb->default_event_handler(btn) == SYS_USB_CONNECTED)
                    {
                        ret = PLUGIN_USB_CONNECTED;
                        goto done;
                    }
                    break;
            }
        }

        if (dirty && TIME_AFTER(*rb->current_tick, next_draw))
        {
            draw();
            dirty = false;
            next_draw = *rb->current_tick + HZ / 25;
        }
    }

done:
    rb->app_mic_close(mic);
    configfile_save(CFG_FILE, config, ARRAYLEN(config), CFG_VERSION);
    backlight_use_settings();
#if (CONFIG_PLATFORM & PLATFORM_ANDROID)
    rb->keep_screen_on(false);
#endif
    adw_end();
    if (resume)
        rb->audio_resume();
    return ret;
}
