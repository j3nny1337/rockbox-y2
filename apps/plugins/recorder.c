/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Recorder (rockbox-player, Innioasis Y2).
 *
 * Records the microphone (HAVE_APP_MIC: the built-in one, or a wired
 * headset's when one is plugged in; Android picks) to WAV files in
 * Recordings on the card, which play back like any other track. Laid out
 * like the FM radio screen: the time on the tile, the input, gain and space
 * on the right with a level meter, the file along the bottom.
 *
 *   Centre / Play   record, pause, resume
 *   Scroll wheel    gain (0 to +30 dB)
 *   Menu            stop and save; when not recording, leave
 *
 * The level meter runs before recording too, so the gain can be set first.
 * Left alone for a few minutes without recording, the microphone is closed
 * (the device can sleep then); any button opens it again.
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

#define RATE          44100
#define CHUNK         1024              /* samples per microphone read */
#define WRITE_BYTES   (64 * 1024)       /* written to the file in pieces this big */
#define HEADER_EVERY  (HZ * 5)          /* sizes in the header kept current */
#define MIN_FREE_KB   (20 * 1024)       /* stop with this little space left */
#define MAX_DATA      0xF0000000u       /* WAV's limit is 4 GB */
#define LOW_BATTERY   3                 /* % */
/* the button data on keys the power button's double/triple press posts
   (firmware/target/hosted/android/powerkey-android.h) */
#define POWERKEY_BUTTON_DATA 0x504b

/* ---------------------------------------------------------------- settings */

static int gain_db = 6;                 /* the microphone is quiet */
#define GAIN_MAX  30
#define GAIN_STEP 3

#define CFG_FILE    "recorder.cfg"
#define CFG_VERSION 1
static struct configdata config[] = {
    { TYPE_INT, 0, GAIN_MAX, { .int_p = &gain_db }, "gain", NULL },
};

/* 10^(dB/20) in 1/4096ths, 0..30 dB in 3 dB steps */
static const int gain_q12[] = {
    4096, 5786, 8173, 11546, 16310, 23039, 32545, 45973, 64941, 91734, 129582
};

/* ------------------------------------------------------------------ state */

enum rec_state { READY, RECORDING, PAUSED };
static enum rec_state state = READY;

static int mic = -1;
static int input = APP_MIC_BUILTIN;
static char dir[MAX_PATH];             /* where recordings go */
static char storage[MAX_PATH];         /* the storage it's on (free space) */
static char path[MAX_PATH];            /* the current/last recording */
static char shown_name[64];            /* its name, as shown */
static int fd = -1;
static unsigned long data_bytes;       /* PCM written so far */
static long data_size_at;              /* offset of the data chunk's size */
static long header_due;
static long free_kb = -1;
static long free_due;
static long input_due;

static unsigned char wbuf[WRITE_BYTES];
static int wfill;

/* the meter: peak of the latest chunk (dBFS), held peak, clipping */
static float level_db = -90;
static float held_db = -90;
static long held_until;
static long clip_until;

/* ------------------------------------------------------------- WAV files */

static void put16(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void put32(unsigned char *p, unsigned long v)
{
    p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

/* one LIST/INFO entry: id, size, text with its NUL, padded to even */
static int info_entry(unsigned char *p, const char *id, const char *text)
{
    int n = rb->strlen(text) + 1, padded = (n + 1) & ~1;
    rb->memcpy(p, id, 4);
    put32(p + 4, n);
    rb->memset(p + 8, 0, padded);
    rb->memcpy(p + 8, text, n - 1);
    return 8 + padded;
}

static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

/* RIFF, fmt, LIST/INFO (so Now Playing shows a title), data: sizes 0 until
 * the header is updated */
static bool write_header(struct tm *tm)
{
    unsigned char h[512];
    char title[64], date[16];
    rb->snprintf(title, sizeof title, "Recording %d %s %02d:%02d",
                 tm->tm_mday, months[tm->tm_mon % 12], tm->tm_hour, tm->tm_min);
    rb->snprintf(date, sizeof date, "%04d-%02d-%02d",
                 tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);

    int p = 0;
    rb->memcpy(h, "RIFF", 4); put32(h + 4, 0); rb->memcpy(h + 8, "WAVE", 4);
    p = 12;
    rb->memcpy(h + p, "fmt ", 4); put32(h + p + 4, 16);
    put16(h + p + 8, 1);                   /* PCM */
    put16(h + p + 10, 1);                  /* mono */
    put32(h + p + 12, RATE);
    put32(h + p + 16, RATE * 2);
    put16(h + p + 20, 2);
    put16(h + p + 22, 16);
    p += 24;
    int list = p;
    rb->memcpy(h + p, "LIST", 4); rb->memcpy(h + p + 8, "INFO", 4);
    p += 12;
    p += info_entry(h + p, "INAM", title);
    p += info_entry(h + p, "IART", "Recorder");
    p += info_entry(h + p, "IPRD", "Recordings");
    p += info_entry(h + p, "ICRD", date);
    put32(h + list + 4, p - list - 8);
    rb->memcpy(h + p, "data", 4); put32(h + p + 4, 0);
    data_size_at = p + 4;
    p += 8;
    return rb->write(fd, h, p) == p;
}

static void update_header(void)
{
    unsigned char b[4];
    long end = data_size_at + 4 + data_bytes;
    put32(b, end - 8);
    rb->lseek(fd, 4, SEEK_SET);
    rb->write(fd, b, 4);
    put32(b, data_bytes);
    rb->lseek(fd, data_size_at, SEEK_SET);
    rb->write(fd, b, 4);
    rb->lseek(fd, end, SEEK_SET);
}

static bool flush_pcm(void)
{
    if (wfill && rb->write(fd, wbuf, wfill) != wfill)
        return false;
    wfill = 0;
    return true;
}

static void pick_dir(void)
{
    /* the card, else internal storage (the simulator: its disk) */
    static const char *const roots[] = { "/storage/sdcard1", "/storage/sdcard0" };
    rb->strlcpy(storage, "/", sizeof storage);
    for (unsigned i = 0; i < ARRAYLEN(roots); i++)
        if (rb->dir_exists(roots[i]))
        {
            rb->strlcpy(storage, roots[i], sizeof storage);
            break;
        }
    rb->snprintf(dir, sizeof dir, "%s/Recordings",
                 storage[1] ? storage : "");
    /* made now, not at the first recording; the free space is measured on
       the storage itself either way ("/" on Android is the small root
       file system, which looked full) */
    if (!rb->dir_exists(dir))
        rb->mkdir(dir);
}

static bool start_recording(void)
{
    struct tm *tm = rb->get_time();
    if (!rb->dir_exists(dir))
        rb->mkdir(dir);
    rb->snprintf(path, sizeof path, "%s/%04d-%02d-%02d %02d.%02d.%02d.wav", dir,
                 tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                 tm->tm_hour, tm->tm_min, tm->tm_sec);
    fd = rb->open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0 || !write_header(tm))
    {
        if (fd >= 0)
            rb->close(fd);
        fd = -1;
        rb->splash(HZ * 2, "Can't create the recording");
        return false;
    }
    rb->snprintf(shown_name, sizeof shown_name, "%s",
                 rb->strrchr(path, '/') + 1);
    data_bytes = 0;
    wfill = 0;
    header_due = *rb->current_tick + HEADER_EVERY;
    state = RECORDING;
    return true;
}

static void stop_recording(const char *why)
{
    if (fd >= 0)
    {
        flush_pcm();
        update_header();
        rb->close(fd);
        fd = -1;
        int secs = data_bytes / (RATE * 2);
        rb->splashf(HZ * 2, "%s%s (%d:%02d)", why ? why : "Saved ", shown_name,
                    secs / 60, secs % 60);
    }
    state = READY;
}

/* ---------------------------------------------------------------- input */

static void process(int16_t *s, int n)
{
    int g = gain_q12[gain_db / GAIN_STEP];
    int peak = 0;
    bool clipped = false;
    for (int i = 0; i < n; i++)
    {
        int v = (s[i] * g) >> 12;
        if (v > 32767)  { v = 32767;  clipped = true; }
        if (v < -32768) { v = -32768; clipped = true; }
        s[i] = v;
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    long now = *rb->current_tick;
    level_db = peak > 0 ? (float)adw_db(peak / 32768.0) : -90;
    if (level_db >= held_db || TIME_AFTER(now, held_until))
    {
        held_db = level_db;
        held_until = now + HZ * 3 / 2;
    }
    if (clipped || peak >= 32700)
        clip_until = now + HZ * 2;

    if (state == RECORDING)
    {
        const unsigned char *b = (const unsigned char *)s;
        int bytes = n * 2;
        while (bytes > 0)
        {
            int k = MIN(bytes, WRITE_BYTES - wfill);
            rb->memcpy(wbuf + wfill, b, k);
            wfill += k; b += k; bytes -= k;
            data_bytes += k;
            if (wfill == WRITE_BYTES && !flush_pcm())
            {
                stop_recording("The card is full: saved ");
                return;
            }
        }
    }
}

/* ------------------------------------------------------------- drawing */

static void time_text(char *buf, size_t size, unsigned long secs, bool *hours)
{
    *hours = secs >= 3600;
    if (*hours)
        rb->snprintf(buf, size, "%lu:%02lu", secs / 3600, secs / 60 % 60);
    else
        rb->snprintf(buf, size, "%lu:%02lu", secs / 60, secs % 60);
}

static void draw(void)
{
    const struct adw_fonts *f = &adw_font;
    char buf[64];
    struct adw_rgb tile = state == RECORDING ? ADW_RED
                        : state == PAUSED    ? ADW_IDLE : ADW_BLUE;

    adw_clear();

    /* the tile: how long */
    adw_round_rect(ADW_TILE_X, ADW_TILE_Y, ADW_TILE_SIZE, ADW_TILE_SIZE, 18, tile);
    bool hours;
    time_text(buf, sizeof buf, data_bytes / (RATE * 2), &hours);
    adw_text_centered(135, 72, buf, f->big, ADW_WHITE);
    const char *what = state == RECORDING ? "Recording"
                     : state == PAUSED    ? "Paused" : "Ready";
    if (hours)
        rb->snprintf(buf, sizeof buf, "%s (h:mm)", what);
    else
        rb->strlcpy(buf, what, sizeof buf);
    adw_text_centered(135, 208, buf, f->text, ADW_TILE_TEXT);

    /* the right: input, gain, space */
    adw_text(ADW_RIGHT_X, ADW_LINE1_Y, "Recorder", f->bold, ADW_WHITE);
    adw_text(ADW_RIGHT_X, ADW_LINE2_Y,
             input == APP_MIC_HEADSET ? "Headset mic" : "Built-in mic",
             f->text, ADW_WHITE);
    rb->snprintf(buf, sizeof buf, "Gain +%d dB", gain_db);
    adw_text(ADW_RIGHT_X, ADW_LINE3_Y, buf, f->text, ADW_SOFT);
    if (free_kb >= 0)
    {
        long mins = (long)((long long)free_kb * 1024 / (RATE * 2) / 60);
        if (mins >= 600)
            rb->snprintf(buf, sizeof buf, "%ld h left", mins / 60);
        else if (mins >= 60)
            rb->snprintf(buf, sizeof buf, "%ld h %ld min left", mins / 60, mins % 60);
        else
            rb->snprintf(buf, sizeof buf, "%ld min left", mins);
    }
    else
        rb->strlcpy(buf, "44.1 kHz mono", sizeof buf);
    adw_text(ADW_RIGHT_X, ADW_LINE4_Y, buf, f->text, ADW_DIM);

    /* the level meter: -60..0 dBFS, the held peak as a tick */
    {
        const int x0 = ADW_RIGHT_X, y = ADW_METER_Y + 4, w = ADW_METER_W, h = 14;
        bool clip = mic >= 0 && TIME_BEFORE(*rb->current_tick, clip_until);
        adw_round_rect(x0, y, w, h, 7, ADW_IDLE);
        if (mic >= 0)
        {
            float l = level_db < -60 ? -60 : level_db;
            int lw = (int)((l + 60) * w / 60);
            if (lw >= 14)
                adw_round_rect(x0, y, lw, h, 7, clip ? ADW_RED : ADW_BLUE);
            float hd = held_db < -60 ? -60 : held_db;
            int hx = x0 + (int)((hd + 60) * (w - 3) / 60);
            if (held_db > -60)
            {
                rb->lcd_set_foreground(ADW_WHITE);
                rb->lcd_fillrect(hx, y - 3, 3, h + 6);
            }
            if (clip)
                rb->strlcpy(buf, "Too loud", sizeof buf);
            else if (held_db > -90)
                rb->snprintf(buf, sizeof buf, "Peak %d dB", (int)(held_db - 0.5f));
            else
                rb->strlcpy(buf, "Silence", sizeof buf);
            adw_text(x0, y + 22, buf, f->text, clip ? LCD_RGBPACK(0xf6, 0x61, 0x51)
                                                     : ADW_DIM);
        }
        else
            adw_text(x0, y + 22, "Mic off: press a key", f->text, ADW_DIM);
    }

    /* the bottom bar: the recording, or what to press */
    rb->lcd_set_foreground(ADW_LINE);
    rb->lcd_hline(0, LCD_WIDTH - 1, ADW_BAR_Y);
    if (state != READY)
        adw_text_centered(240, 314, shown_name, f->text, ADW_SOFT);
    else if (shown_name[0])
    {
        rb->snprintf(buf, sizeof buf, "Saved: %s", shown_name);
        adw_text_centered(240, 314, buf, f->text, ADW_DIM);
    }
    else
        adw_text_centered(240, 314, "Centre: record  ·  Wheel: gain",
                          f->text, ADW_DIM);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    rb->lcd_update();
}

/* ------------------------------------------------------------------ main */

#define IDLE_MIC_OFF (HZ * 60 * 5)     /* not recording: close the mic after */
static long last_press;

static void toggle(void)
{
    if (state == READY)
    {
        if (free_kb >= 0 && free_kb < MIN_FREE_KB)
            rb->splash(HZ * 2, "The card is full");
        else
            start_recording();
    }
    else if (state == RECORDING)
    {
        state = PAUSED;
        flush_pcm();
        update_header();
    }
    else
        state = RECORDING;
}

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    enum plugin_status ret = PLUGIN_OK;

    configfile_load(CFG_FILE, config, ARRAYLEN(config), CFG_VERSION);
    gain_db = gain_db / GAIN_STEP * GAIN_STEP;
    if (gain_db < 0 || gain_db > GAIN_MAX) gain_db = 6;

    mic = rb->app_mic_open(RATE);
    if (mic < 0)
    {
        rb->splash(HZ * 3, "The microphone isn't available "
                           "(the Rockbox microphone helper is missing)");
        return PLUGIN_ERROR;
    }

    /* the music would be in the recording: pause it, resume it after */
    bool resume = (rb->audio_status() & (AUDIO_STATUS_PLAY | AUDIO_STATUS_PAUSE))
                  == AUDIO_STATUS_PLAY;
    if (resume)
        rb->audio_pause();

    pick_dir();
    input = rb->app_mic_input();
    free_kb = rb->app_storage_free_kb(storage);
    long now = *rb->current_tick;
    free_due = input_due = now + HZ * 2;
    last_press = now;
    adw_begin();

    long next_draw = 0;
    while (true)
    {
        now = *rb->current_tick;
        bool on = state == RECORDING || TIME_BEFORE(now, last_press + IDLE_MIC_OFF);

        /* left alone and not recording: no need for the microphone */
        if (!on && mic >= 0)
        {
            rb->app_mic_close(mic);
            mic = -1;
            next_draw = 0;
        }
        else if (on && mic < 0)
        {
            mic = rb->app_mic_open(RATE);
            if (mic < 0 && state != READY)
                stop_recording("The microphone stopped: saved ");
        }

        if (mic >= 0)
        {
            int16_t chunk[CHUNK];
            int n = rb->app_mic_read(mic, chunk, CHUNK, 20);
            if (n < 0)
            {
                rb->app_mic_close(mic);
                mic = -1;
                if (state != READY)
                    stop_recording("The microphone stopped: saved ");
            }
            else if (n > 0)
                process(chunk, n);
        }

        if (state != READY && fd >= 0 && TIME_AFTER(now, header_due))
        {
            if (!flush_pcm())
                stop_recording("The card is full: saved ");
            else
                update_header();
            header_due = now + HEADER_EVERY;
        }
        if (TIME_AFTER(now, free_due))
        {
            free_kb = rb->app_storage_free_kb(storage);
            free_due = now + HZ * 5;
            if (state == RECORDING && free_kb >= 0 && free_kb < MIN_FREE_KB)
                stop_recording("The card is full: saved ");
            if (state == RECORDING && data_bytes >= MAX_DATA)
                stop_recording("The file is at its 4 GB limit: saved ");
            if (state != READY && rb->battery_level() <= LOW_BATTERY)
                stop_recording("The battery is low: saved ");
        }
        if (on && TIME_AFTER(now, input_due))
        {
            input = rb->app_mic_input();
            input_due = now + HZ * 2;
        }

        long btn = rb->button_get_w_tmo(mic >= 0 ? 0 : HZ / 5);
        if (btn == BUTTON_REDRAW)
            next_draw = 0;          /* the screen came back: draw it now */
        else if (btn == BUTTON_MULTIMEDIA_PLAYPAUSE
                 && rb->button_get_data() == POWERKEY_BUTTON_DATA)
            ;                       /* the power button's double press is
                                       for the music, not the recording */
        else if (btn != BUTTON_NONE && !(btn & BUTTON_REL))
        {
            bool was_off = !on;
            last_press = now;
            if (was_off)            /* this press just wakes the microphone */
            {
                next_draw = 0;
                continue;
            }
            switch (btn & ~BUTTON_REPEAT)
            {
                case BUTTON_DPAD_CENTER:
                case BUTTON_MULTIMEDIA_PLAYPAUSE:
                    if (!(btn & BUTTON_REPEAT))
                        toggle();
                    break;
                case BUTTON_DPAD_DOWN:
                    if (gain_db < GAIN_MAX) gain_db += GAIN_STEP;
                    break;
                case BUTTON_DPAD_UP:
                    if (gain_db > 0) gain_db -= GAIN_STEP;
                    break;
                case BUTTON_BACK:
                case BUTTON_MENU:
                    if (btn & BUTTON_REPEAT)
                        break;
                    if (state != READY)
                        stop_recording(NULL);
                    else
                        goto done;
                    break;
                default:
                    if (rb->default_event_handler(btn) == SYS_USB_CONNECTED)
                    {
                        ret = PLUGIN_USB_CONNECTED;
                        goto done;
                    }
                    break;
            }
            next_draw = 0;
        }

        if (TIME_AFTER(now, next_draw))
        {
            draw();
            next_draw = now + (mic >= 0 ? HZ / 15 : HZ * 5);
        }
    }

done:
    if (state != READY)
        stop_recording(NULL);
    if (mic >= 0)
        rb->app_mic_close(mic);
    configfile_save(CFG_FILE, config, ARRAYLEN(config), CFG_VERSION);
    adw_end();
    if (resume)
        rb->audio_resume();
    return ret;
}
