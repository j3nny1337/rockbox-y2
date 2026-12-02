/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2002 by Linus Nielsen Feltzing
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
#include <stdbool.h>
#include <stdlib.h>
#include "config.h"
#include "debug.h"
#include "tuner.h"
#ifdef HAVE_RDS_CAP
#include <strlcpy.h>
#include "system.h"
#include "rds.h"
#endif

#if CONFIG_TUNER

static int frequency = 0;
static bool mono = false;

static bool powered = false;

/* the simulator's stations, and their signal in dBm (as the Y2's chip
 * reports it); anything else reads as noise */
static bool station(int f) { return f == 89100000 || f == 99500000; }
#define SIM_RSSI_STATION  (-50)
#define SIM_RSSI_NOISE    (-95)

void tuner_init(void)
{
}

int tuner_set(int setting, int value)
{
    switch(setting)
    {
        case RADIO_SLEEP:
            break;

        case RADIO_FREQUENCY:
            frequency = value;
            break;

        case RADIO_SCAN_FREQUENCY:
            /* a seek stops at the one station (99.5 MHz), as a real tuner
             * stops where there is signal */
            frequency = value;
            return station(frequency);

        case RADIO_MUTE:
            break;

        case RADIO_FORCE_MONO:
            mono = (value != 0);
            break;

        default:
            return -1;
    }

    return 1;
}

int tuner_get(int setting)
{
    int val = 0;
    
    switch(setting)
    {
        case RADIO_PRESENT:
            val = 1; /* true */
            break;

        case RADIO_TUNED:
            val = station(frequency);
            break;

        case RADIO_STEREO:
            val = station(frequency) && !mono;
            break;
            
#ifdef HAVE_RADIO_RSSI
        case RADIO_RSSI_MIN:
            val = -110;
            break;
        case RADIO_RSSI_MAX:
            val = -40;
            break;
        case RADIO_RSSI:
            val = station(frequency) ? SIM_RSSI_STATION : SIM_RSSI_NOISE;
            break;
#endif

        case RADIO_ALL: /* debug query */
            break;
    }
    return val;
}

bool tuner_power(bool status)
{
    bool oldstatus = powered;
    powered = status;
    return oldstatus;
}

#ifdef HAVE_RDS_CAP
size_t tuner_get_rds_info(int setting, void *dst, size_t dstsize)
{
    /* TODO: integrate this into tuner_get/set */
    static const unsigned char info_id_tbl[] =
    {
        [RADIO_RDS_NAME]         = RDS_INFO_PS,
        [RADIO_RDS_TEXT]         = RDS_INFO_RT,
        [RADIO_RDS_PROGRAM_INFO] = RDS_INFO_PI,
        [RADIO_RDS_CURRENT_TIME] = RDS_INFO_CT,
    };

    if ((unsigned int)setting >= ARRAYLEN(info_id_tbl))
        return 0;

    switch (info_id_tbl[setting])
    {
    case RDS_INFO_PI:
        if (dstsize >= sizeof (uint16_t)) {
            *(uint16_t *)dst = 0;
        }
        dstsize = sizeof (uint16_t);
        break;
    case RDS_INFO_PS:
        dstsize = strlcpy(dst, "Rockbox Radio", dstsize);
        break;
    case RDS_INFO_RT:
        dstsize = strlcpy(dst, "http://www.rockbox.org", dstsize);
        break;
    case RDS_INFO_CT:
        if (dstsize >= sizeof (time_t)) {
            *(time_t *)dst = 0;
        }
        dstsize = sizeof (time_t);
        break;

    default:
        dstsize = 0;
    }

    return dstsize;
}
#endif /* HAVE_RDS_CAP */
#endif /* CONFIG_TUNER */
