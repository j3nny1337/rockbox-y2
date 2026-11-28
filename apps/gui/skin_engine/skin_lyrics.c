/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2026
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

#include "config.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "file.h"
#include "string-extra.h"
#include "rbunicode.h"
#include "settings.h"
#include "misc.h"
#include "font.h"
#include "skin_engine.h"
#include "skin_lyrics.h"

#define LYRICS_LINE_SIZE  512          /* longest .lrc source line read */
#define LYRICS_TEXT_SIZE  (16 * 1024)  /* decoded UTF-8 line text */
#define LYRICS_MAX_LINES  512          /* timed lines kept */
#define LYRICS_MAX_STAMPS 16           /* timestamps on one source line */

#define NO_TRANS 0xFFFF

struct lyric_line {
    long time;              /* ms from start of track */
    unsigned short text;    /* offset into lyrics.text */
    unsigned short trans;   /* translation's offset, or NO_TRANS */
};

/* Translations: in a file with a [tr:<lang>] tag, a line whose time stamps
 * exactly repeat the previous line's is that line's translation:
 *   [tr:en]
 *   [00:12.30]Te quiero
 *   [00:12.30]I love you
 * Without the tag repeated stamps are ordinary lines (some files time every
 * line [00:00.00]), so translations have to be opted into. */
static struct {
    long stamps[LYRICS_MAX_STAMPS];
    int nstamps;
    int first, count;       /* the entries the previous line produced */
    bool empty, paired;
} prev_src;

static struct {
    char path[MAX_PATH];    /* audio file the cache belongs to */
    int count;
    long offset;            /* [offset:] tag, ms */
    bool utf8;
    bool tr_tag;            /* file has a [tr:] tag */
    bool has_trans;         /* at least one line has a translation */
    unsigned gen;           /* bumped on every load */
    size_t text_used;
    struct lyric_line lines[LYRICS_MAX_LINES];
    char text[LYRICS_TEXT_SIZE];
} lyrics;

bool skin_lyrics_view = false;

void skin_lyrics_toggle_view(void)
{
    skin_lyrics_view = !skin_lyrics_view;
    skin_request_full_update(WPS);
}

/* Strict UTF-8 validation; if a file isn't UTF-8 it is decoded with the
 * user's default codepage instead. */
static bool is_valid_utf8(const unsigned char *s, size_t len)
{
    size_t i = 0;
    while (i < len)
    {
        unsigned char c = s[i];
        int n;
        if (c < 0x80)              n = 0;
        else if ((c & 0xE0) == 0xC0 && c >= 0xC2) n = 1;
        else if ((c & 0xF0) == 0xE0) n = 2;
        else if ((c & 0xF8) == 0xF0 && c <= 0xF4) n = 3;
        else return false;
        if (n && i + n >= len)
            return false;   /* sequence runs past the end */
        for (int k = 1; k <= n; k++)
            if ((s[i + k] & 0xC0) != 0x80)
                return false;
        i += n + 1;
    }
    return true;
}

/* "mm:ss", "mm:ss.x", "mm:ss.xx", "mm:ss.xxx" or "mm:ss:xx" -> ms, -1 if not
 * a time stamp. */
static long parse_time(const char *s)
{
    long min = 0, sec = 0, frac = 0;
    int digits = 0;

    if (!isdigit((unsigned char)*s))
        return -1;
    while (isdigit((unsigned char)*s))
        min = min * 10 + (*s++ - '0');
    if (*s++ != ':' || !isdigit((unsigned char)*s))
        return -1;
    while (isdigit((unsigned char)*s))
        sec = sec * 10 + (*s++ - '0');
    if (*s == '.' || *s == ':')
    {
        s++;
        while (isdigit((unsigned char)*s) && digits < 3)
        {
            frac = frac * 10 + (*s++ - '0');
            digits++;
        }
        while (isdigit((unsigned char)*s))
            s++;
        while (digits++ < 3)
            frac *= 10;
    }
    if (*s != '\0')
        return -1;
    return (min * 60 + sec) * 1000 + frac;
}

/* Append `len` bytes of line text to the text pool, dropping enhanced-LRC
 * word stamps ("<mm:ss.xx>") and surrounding whitespace.
 * Returns the pool offset, or -1 when the pool is full. */
static int store_text(const char *s, size_t len)
{
    char tmp[LYRICS_LINE_SIZE];
    size_t n = 0;

    for (size_t i = 0; i < len && n < sizeof(tmp) - 1; i++)
    {
        if (s[i] == '<')
        {
            const char *close = memchr(&s[i], '>', len - i);
            if (close && isdigit((unsigned char)s[i + 1]))
            {
                i = close - s;
                continue;
            }
        }
        tmp[n++] = s[i];
    }
    while (n > 0 && isspace((unsigned char)tmp[n - 1]))
        n--;
    size_t start = 0;
    while (start < n && isspace((unsigned char)tmp[start]))
        start++;
    tmp[n] = '\0';

    size_t avail = LYRICS_TEXT_SIZE - lyrics.text_used;
    char *dst = &lyrics.text[lyrics.text_used];
    size_t used;

    if (lyrics.utf8)
    {
        used = n - start + 1;
        if (used > avail)
            return -1;
        memcpy(dst, &tmp[start], used);
    }
    else
    {
        /* worst case 3 bytes of UTF-8 per source byte */
        if ((n - start) * 3 + 1 > avail)
            return -1;
        unsigned char *end = iso_decode_ex((const unsigned char *)&tmp[start],
                                           (unsigned char *)dst,
                                           global_settings.default_codepage,
                                           n - start, avail - 1);
        *end = '\0';
        used = (char *)end - dst + 1;
    }
    int off = lyrics.text_used;
    lyrics.text_used += used;
    return off;
}

static void parse_line(char *s, char *end)
{
    long stamps[LYRICS_MAX_STAMPS];
    int nstamps = 0;

    while (s < end && isspace((unsigned char)*s))
        s++;
    while (s < end && *s == '[')
    {
        char *close = memchr(s, ']', end - s);
        if (!close)
            break;
        *close = '\0';
        char *tag = s + 1;
        long t = parse_time(tag);
        if (t >= 0)
        {
            if (nstamps < LYRICS_MAX_STAMPS)
                stamps[nstamps++] = t;
        }
        else if (!strncasecmp(tag, "offset:", 7))
            lyrics.offset = atol(tag + 7);
        else if (!strncasecmp(tag, "tr:", 3))
            lyrics.tr_tag = true;
        s = close + 1;
    }
    if (nstamps == 0)
        return;     /* metadata ([ar:], [ti:]...) or untimed text */

    int text = store_text(s, end - s);
    if (text < 0)
        return;
    bool empty = lyrics.text[text] == '\0';

    if (lyrics.tr_tag && !prev_src.paired && !prev_src.empty && !empty &&
        prev_src.count > 0 && prev_src.nstamps == nstamps &&
        !memcmp(prev_src.stamps, stamps, nstamps * sizeof(stamps[0])))
    {
        for (int i = 0; i < prev_src.count; i++)
            lyrics.lines[prev_src.first + i].trans = text;
        prev_src.paired = true;
        lyrics.has_trans = true;
        return;
    }

    memcpy(prev_src.stamps, stamps, nstamps * sizeof(stamps[0]));
    prev_src.nstamps = nstamps;
    prev_src.first = lyrics.count;
    prev_src.count = 0;
    prev_src.empty = empty;
    prev_src.paired = false;
    for (int i = 0; i < nstamps && lyrics.count < LYRICS_MAX_LINES; i++)
    {
        lyrics.lines[lyrics.count].time = stamps[i];
        lyrics.lines[lyrics.count].text = text;
        lyrics.lines[lyrics.count].trans = NO_TRANS;
        lyrics.count++;
        prev_src.count++;
    }
}

static void sort_lines(void)
{
    /* insertion sort: stable, and files are almost always already sorted */
    for (int i = 1; i < lyrics.count; i++)
    {
        struct lyric_line l = lyrics.lines[i];
        int j = i - 1;
        while (j >= 0 && lyrics.lines[j].time > l.time)
        {
            lyrics.lines[j + 1] = lyrics.lines[j];
            j--;
        }
        lyrics.lines[j + 1] = l;
    }
}

static void load(const char *audio_path)
{
    char lrc_path[MAX_PATH];

    strmemccpy(lyrics.path, audio_path, sizeof(lyrics.path));
    lyrics.gen++;
    lyrics.count = 0;
    lyrics.offset = 0;
    lyrics.text_used = 0;
    lyrics.tr_tag = false;
    lyrics.has_trans = false;
    memset(&prev_src, 0, sizeof(prev_src));

    strmemccpy(lrc_path, audio_path, sizeof(lrc_path));
    char *dot = strrchr(lrc_path, '.');
    char *slash = strrchr(lrc_path, '/');
    if (!dot || (slash && dot < slash))
        dot = lrc_path + strlen(lrc_path);
    if ((size_t)(dot - lrc_path) + 5 > sizeof(lrc_path))
        return;
    strcpy(dot, ".lrc");

    int fd = open(lrc_path, O_RDONLY);
    if (fd < 0)
        return;

    char line[LYRICS_LINE_SIZE];
    bool first = true;
    int len;
    while ((len = read_line(fd, line, sizeof(line))) > 0)
    {
        char *p = line;
        if (first && !memcmp(p, "\xef\xbb\xbf", 3))
            p += 3;     /* UTF-8 BOM */
        first = false;
        size_t n = strlen(p);
        /* decide per line, so one stray byte doesn't garble the whole file */
        lyrics.utf8 = is_valid_utf8((unsigned char *)p, n);
        parse_line(p, p + n);
        if (lyrics.count >= LYRICS_MAX_LINES)
            break;
    }
    close(fd);

    if (lyrics.offset)
    {
        /* positive offset: lyrics appear sooner */
        for (int i = 0; i < lyrics.count; i++)
        {
            long t = lyrics.lines[i].time - lyrics.offset;
            lyrics.lines[i].time = t < 0 ? 0 : t;
        }
    }
    sort_lines();

    /* every line on the same stamp (often [00:00.00]) means the lyrics were
     * never actually synced: treat as no synced lyrics */
    if (lyrics.count > 1 &&
        lyrics.lines[0].time == lyrics.lines[lyrics.count - 1].time)
    {
        lyrics.count = 0;
        lyrics.has_trans = false;
    }
}

static bool ensure_loaded(const struct mp3entry *id3)
{
    if (!id3 || !id3->path[0])
        return false;
    if (strcmp(id3->path, lyrics.path))
        load(id3->path);
    return lyrics.count > 0;
}

/* index of the last line starting at or before `elapsed`, -1 if none */
static int current_index(unsigned long elapsed)
{
    int lo = 0, hi = lyrics.count - 1, found = -1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if ((unsigned long)lyrics.lines[mid].time <= elapsed)
        {
            found = mid;
            lo = mid + 1;
        }
        else
            hi = mid - 1;
    }
    return found;
}

const char *skin_lyrics_get_line(const struct mp3entry *id3,
                                 unsigned long elapsed, int rel, bool trans)
{
    if (!ensure_loaded(id3))
        return NULL;
    int i = current_index(elapsed) + rel;
    if (i < 0 || i >= lyrics.count)
        return NULL;
    unsigned off = trans ? lyrics.lines[i].trans : lyrics.lines[i].text;
    if (off == NO_TRANS)
        return NULL;
    const char *text = &lyrics.text[off];
    return *text ? text : NULL;
}

bool skin_lyrics_available(const struct mp3entry *id3)
{
    return ensure_loaded(id3);
}

bool skin_lyrics_has_translations(const struct mp3entry *id3)
{
    return ensure_loaded(id3) && lyrics.has_trans;
}

/*******************************
 * Two-row wrapping
 *******************************/

struct lyric_wrap {
    const char *text;       /* line text (in lyrics.text) this entry is for */
    int width, font;        /* viewport it was measured for */
    unsigned short first;   /* bytes of text on the first row */
    unsigned short rest;    /* offset where the second row starts */
    bool wrapped;
    bool rest_too_wide;     /* second row needs an ellipsis */
};

/* a few slots: one per lyric line on screen, plus spares for the measuring
 * viewports, so steady-state rendering never re-measures */
#define WRAP_CACHE_SIZE 8
static struct lyric_wrap wrap_cache[WRAP_CACHE_SIZE];
static int wrap_next;
static unsigned wrap_cache_gen;      /* lyrics.gen the cache is valid for */

static int text_width(const char *s, int font)
{
    int w = 0;
    font_getstringsize((const unsigned char *)s, &w, NULL, font);
    return w;
}

static int utf8_char_len(unsigned char c)
{
    if (c < 0xC0) return 1;
    if (c < 0xE0) return 2;
    if (c < 0xF0) return 3;
    return 4;
}

static void compute_wrap(struct lyric_wrap *wr)
{
    const char *t = wr->text;
    size_t len = strlen(t);
    char tmp[LYRICS_LINE_SIZE];

    wr->wrapped = false;
    wr->rest_too_wide = false;
    wr->first = wr->rest = len;
    if (len >= sizeof(tmp) || text_width(t, wr->font) <= wr->width)
        return;
    wr->wrapped = true;

    /* Break at the space that makes the wider of the two rows narrowest
     * (balanced rows), as long as the first row fits. If the line is too
     * long for two rows the second row gets cut off at the edge. */
    int best = -1, best_w = 0;
    for (size_t i = 1; i < len; i++)
    {
        if (t[i] != ' ' || t[i - 1] == ' ')
            continue;
        memcpy(tmp, t, i);
        tmp[i] = '\0';
        int w1 = text_width(tmp, wr->font);
        if (w1 > wr->width)
            break;          /* first rows only get wider from here */
        size_t r = i;
        while (t[r] == ' ')
            r++;
        int w2 = text_width(t + r, wr->font);
        int m = w1 > w2 ? w1 : w2;
        if (best < 0 || m < best_w)
        {
            best = i;
            best_w = m;
        }
    }

    if (best > 0)
    {
        wr->first = best;
        wr->rest = best;
        while (t[wr->rest] == ' ')
            wr->rest++;
        wr->rest_too_wide = text_width(t + wr->rest, wr->font) > wr->width;
        return;
    }

    /* no usable space (e.g. Japanese/Chinese, or one huge word): break at the
     * last character that fits */
    size_t i = 0, fit = 0;
    while (i < len)
    {
        size_t next = i + utf8_char_len((unsigned char)t[i]);
        if (next > len)
            break;
        memcpy(tmp, t, next);
        tmp[next] = '\0';
        if (text_width(tmp, wr->font) > wr->width)
            break;
        fit = next;
        i = next;
    }
    if (fit == 0)
        fit = utf8_char_len((unsigned char)t[0]);
    wr->first = wr->rest = fit;
    wr->rest_too_wide = text_width(t + wr->rest, wr->font) > wr->width;
}

/* Longest prefix of `s` that fits in `width` with "..." appended, in `buf`. */
static const char *ellipsize(const char *s, int width, int font,
                             char *buf, size_t buf_size)
{
    /* plain dots: many Rockbox fonts have no U+2026 glyph */
    static const char ell[] = "...";
    size_t len = strlen(s), fit = 0, i = 0;

    if (buf_size < sizeof(ell) + 1)
        return s;
    while (i < len)
    {
        size_t next = i + utf8_char_len((unsigned char)s[i]);
        if (next > len || next + sizeof(ell) > buf_size)
            break;
        memcpy(buf, s, next);
        memcpy(buf + next, ell, sizeof(ell));   /* includes the '\0' */
        if (text_width(buf, font) > width)
            break;
        fit = next;
        i = next;
    }
    while (fit > 0 && s[fit - 1] == ' ')
        fit--;
    memcpy(buf, s, fit);
    memcpy(buf + fit, ell, sizeof(ell));
    return buf;
}

const char *skin_text_ellipsize(const char *text, int width, int font,
                                char *buf, size_t buf_size)
{
    if (text_width(text, font) <= width)
    {
        strmemccpy(buf, text, buf_size);
        return buf;
    }
    return ellipsize(text, width, font, buf, buf_size);
}

bool skin_text_fits(const char *text, int width, int font)
{
    return text_width(text, font) <= width;
}

const char *skin_text_row(const char *text, int row, int width, int font,
                          char *buf, size_t buf_size)
{
    struct lyric_wrap wr = { .text = text, .width = width, .font = font };
    compute_wrap(&wr);
    if (row == 0)
    {
        size_t n = wr.first < buf_size ? wr.first : buf_size - 1;
        memcpy(buf, text, n);
        buf[n] = '\0';
        return buf;
    }
    if (!wr.wrapped || !text[wr.rest])
        return NULL;
    if (wr.rest_too_wide)
        return ellipsize(text + wr.rest, width, font, buf, buf_size);
    strmemccpy(buf, text + wr.rest, buf_size);
    return buf;
}

static struct lyric_wrap *get_wrap(const char *text, int width, int font)
{
    if (wrap_cache_gen != lyrics.gen)
    {
        /* lyrics reloaded: text offsets now point at different lines */
        memset(wrap_cache, 0, sizeof(wrap_cache));
        wrap_cache_gen = lyrics.gen;
    }
    for (int i = 0; i < WRAP_CACHE_SIZE; i++)
    {
        struct lyric_wrap *wr = &wrap_cache[i];
        if (wr->text == text && wr->width == width && wr->font == font)
            return wr;
    }
    struct lyric_wrap *wr = &wrap_cache[wrap_next];
    wrap_next = (wrap_next + 1) % WRAP_CACHE_SIZE;
    wr->text = text;
    wr->width = width;
    wr->font = font;
    compute_wrap(wr);
    return wr;
}

const char *skin_lyrics_get_single(const struct mp3entry *id3,
                                   unsigned long elapsed, int rel, bool trans,
                                   int width, int font,
                                   char *buf, size_t buf_size)
{
    const char *text = skin_lyrics_get_line(id3, elapsed, rel, trans);
    if (!text || text_width(text, font) <= width)
        return text;
    return ellipsize(text, width, font, buf, buf_size);
}

const char *skin_lyrics_get_wrapped(const struct mp3entry *id3,
                                    unsigned long elapsed, int rel, bool trans,
                                    int row, int width, int font,
                                    char *buf, size_t buf_size)
{
    const char *text = skin_lyrics_get_line(id3, elapsed, rel, trans);
    if (!text)
        return NULL;

    struct lyric_wrap *wr = get_wrap(text, width, font);
    if (row == 0)
    {
        if (!wr->wrapped)
            return text;
        size_t n = wr->first < buf_size ? wr->first : buf_size - 1;
        memcpy(buf, text, n);
        buf[n] = '\0';
        return buf;
    }
    if (!wr->wrapped || !text[wr->rest])
        return NULL;
    const char *rest = text + wr->rest;
    if (!wr->rest_too_wide)
        return rest;
    return ellipsize(rest, width, font, buf, buf_size);
}
