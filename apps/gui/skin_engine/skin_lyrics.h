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

#ifndef _SKIN_LYRICS_H_
#define _SKIN_LYRICS_H_

#include <stdbool.h>
#include "metadata.h"

/* Synced (.lrc) lyrics for skins.
 *
 * The .lrc file next to the playing track (same name, .lrc extension) is
 * parsed once per track and cached; lookups after that are a binary search.
 */

/* Toggled by the "Toggle Lyrics View" hotkey, read by the %yv skin tag. */
extern bool skin_lyrics_view;

/* Line `rel` lines away from the line active at `elapsed` (ms) for the track
 * described by `id3`: 0 = current line, -1 = previous, 1 = next...
 * `trans` selects the line's translation instead of the original.
 * Returns NULL when there is no such line or it is empty. */
const char *skin_lyrics_get_line(const struct mp3entry *id3,
                                 unsigned long elapsed, int rel, bool trans);

/* true if the track has a parsable .lrc file with at least one timed line. */
bool skin_lyrics_available(const struct mp3entry *id3);

/* true if any line has a translation (file has a [tr:] tag and paired lines) */
bool skin_lyrics_has_translations(const struct mp3entry *id3);

/* The whole line on one row, ending in an ellipsis if it is too wide. */
const char *skin_lyrics_get_single(const struct mp3entry *id3,
                                   unsigned long elapsed, int rel, bool trans,
                                   int width, int font,
                                   char *buf, size_t buf_size);

/* Like skin_lyrics_get_line(), but split over two rows for a viewport `width`
 * pixels wide using font `font`. row 0 returns the first row (the whole line
 * if it fits), row 1 the remainder, or NULL if the line fits on one row.
 * The first row may be copied into `buf`. */
const char *skin_lyrics_get_wrapped(const struct mp3entry *id3,
                                    unsigned long elapsed, int rel, bool trans,
                                    int row, int width, int font,
                                    char *buf, size_t buf_size);

void skin_lyrics_toggle_view(void);

/* `text` copied to `buf`, cut short with "..." if it is wider than `width`
 * pixels in `font`. Used by the %yd(<tag>) skin tag. */
const char *skin_text_ellipsize(const char *text, int width, int font,
                                char *buf, size_t buf_size);

/* true if `text` fits in `width` pixels in `font` (%?yf) */
bool skin_text_fits(const char *text, int width, int font);

/* Row 0 or 1 of `text` wrapped over two rows like lyric lines (%yr);
 * row 1 is NULL if it fits on one row and ends in "..." if still too long. */
const char *skin_text_row(const char *text, int row, int width, int font,
                          char *buf, size_t buf_size);

#endif /* _SKIN_LYRICS_H_ */
