/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * A microphone for hosted targets without Rockbox's recording support
 * (HAVE_APP_MIC: the Innioasis Y2): 16-bit mono samples, nothing else.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#ifndef _APP_MIC_H_
#define _APP_MIC_H_

#include <stdint.h>

/* Start recording at rate Hz. Returns a handle (>= 0), or < 0 when there is
 * no microphone (on the Y2: the org.rockbox.y2mic helper app is missing). */
int app_mic_open(int rate);

/* Up to count samples, waiting at most timeout_ms for the first ones.
 * Returns the number read, 0 on a timeout, < 0 once the stream has ended. */
int app_mic_read(int handle, int16_t *buf, int count, int timeout_ms);

void app_mic_close(int handle);

/* Which microphone a recording uses: APP_MIC_HEADSET (a wired headset with a
 * microphone is plugged in) or APP_MIC_BUILTIN; < 0 if unknown. */
#define APP_MIC_BUILTIN 0
#define APP_MIC_HEADSET 1
int app_mic_input(void);

/* Free space in KB on the file system holding path, or < 0. */
long app_storage_free_kb(const char *path);

#endif /* _APP_MIC_H_ */
