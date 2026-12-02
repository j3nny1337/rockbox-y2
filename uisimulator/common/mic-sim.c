/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Simulated microphone (app_mic.h): plays /sim_mic.raw from the simulator's
 * disk (16-bit mono little-endian, at the rate asked for) in a loop, in real
 * time; silence while there is no such file. The file is opened again at
 * each loop, so a test can change the tone by replacing it (the UI tests
 * write guitar strings' tones there). A file /sim_mic_headset stands for a
 * headset microphone being plugged in.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "kernel.h"
#include "debug.h"
#include "file.h"
#include "app_mic.h"

#define SIM_MIC_FILE "/sim_mic.raw"

static int mic_fd = -1;
static int mic_rate;
static long mic_next;       /* current_tick when the next samples are due */
static bool mic_open;

int app_mic_open(int rate)
{
    if (mic_open)
        return -1;
    mic_fd = open(SIM_MIC_FILE, O_RDONLY);
    mic_rate = rate;
    mic_next = current_tick;
    mic_open = true;
    DEBUGF("sim mic: open %d Hz, %s\n", rate,
           mic_fd >= 0 ? SIM_MIC_FILE : "silence");
    return 0;
}

int app_mic_read(int handle, int16_t *buf, int count, int timeout_ms)
{
    (void)handle;
    if (!mic_open)
        return -1;
    /* real time: one tick's worth at a time */
    long wait = mic_next - current_tick;
    if (wait > 0)
    {
        if (wait * 1000 / HZ > timeout_ms)
        {
            sleep(timeout_ms * HZ / 1000);
            return 0;
        }
        sleep(wait);
    }
    int per_tick = mic_rate / HZ;
    if (count > per_tick * 5)
        count = per_tick * 5;
    mic_next += (count + per_tick - 1) / per_tick;
    if (mic_fd < 0)
        mic_fd = open(SIM_MIC_FILE, O_RDONLY);
    int got = 0, rewinds = 0;
    while (mic_fd >= 0 && got < count && rewinds < 2)
    {
        ssize_t n = read(mic_fd, (char *)(buf + got), (count - got) * 2);
        if (n <= 0)
        {
            /* the end: start over from the file as it is now */
            close(mic_fd);
            mic_fd = open(SIM_MIC_FILE, O_RDONLY);
            rewinds++;
            continue;
        }
        rewinds = 0;
        got += n / 2;
    }
    if (got < count)                         /* no file: silence */
        memset(buf + got, 0, (count - got) * 2);
    return count;
}

void app_mic_close(int handle)
{
    (void)handle;
    if (mic_fd >= 0)
        close(mic_fd);
    mic_fd = -1;
    mic_open = false;
}

int app_mic_input(void)
{
    return file_exists("/sim_mic_headset") ? APP_MIC_HEADSET : APP_MIC_BUILTIN;
}

long app_storage_free_kb(const char *path)
{
    (void)path;
    return 8L * 1024 * 1024;    /* a steady 8 GB, for the screenshots */
}
