/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * MediaTek MT6627 FM receiver (Innioasis Y2), driven through the Android
 * kernel's /dev/fm.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#ifndef _MT6627_H_
#define _MT6627_H_

#include <stdbool.h>

#define HAVE_RADIO_RSSI

/* Signal strength scale reported to the skin (%tr) and used for "tuned":
 * dBm as the chip reports it */
#define MT6627_RSSI_MIN   (-110)
#define MT6627_RSSI_MAX   (-40)

void mt6627_init(void);
int mt6627_set(int setting, int value);
int mt6627_get(int setting);

#ifndef CONFIG_TUNER_MULTI
#define tuner_set mt6627_set
#define tuner_get mt6627_get
#endif

#endif /* _MT6627_H_ */
