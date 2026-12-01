/***************************************************************************
 * Android volume buttons: whole stream steps.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#ifndef __VOLUME_STEPS_H__
#define __VOLUME_STEPS_H__

/* Rockbox's volume here is 0..-99 "dB". RockboxPCM.set_volume() plays it at
 * Android's music stream step ceil(n * (99 + v) / 99) (n steps, 15 on the
 * Y2) plus a linear fine gain inside the step, about 1% per dB: too small to
 * hear. So a 1 dB button step was silent for ~6 presses in 7, while with the
 * screen off Android itself moves a whole stream step per press.
 *
 * Return the volume `steps` stream steps away from `vol`. The current step is
 * ceil(n * (98 + vol) / 99): set_volume()'s step, except that the values
 * RockboxPCM.postVolume() reports for Android's own changes (rounded towards
 * 0, so set_volume() would play them a step higher) count as the step Android
 * is at. The result is the loudest volume that set_volume() still plays at
 * the new step, floor(99 * s / n) - 99, so it maps back to exactly that step
 * (and counts as it here). Needs n < 50. */
static inline int android_volume_steps(int vol, int steps, int n)
{
    if (n <= 0 || n >= 50)
        return vol + steps;                     /* not a usable step count */
    if (vol > 0)
        vol = 0;
    if (vol < -99)
        vol = -99;
    int s = (n * (98 + vol) + 98) / 99 + steps;
    if (s < 0)
        s = 0;
    if (s > n)
        s = n;
    return (99 * s) / n - 99;
}

#endif /* __VOLUME_STEPS_H__ */
