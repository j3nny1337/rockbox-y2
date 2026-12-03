/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Power button multi-press (Innioasis Y2): pressed twice quickly, play or
 * pause; three times, the next track. Android still turns the screen on
 * and off with each press, as usual; one press does nothing else.
 *
 * Header only, no Android or Rockbox dependencies, so the host unit tests
 * (rockbox-player tests/unit) check the timing rules. Times in ms.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#ifndef POWER_MULTIPRESS_H
#define POWER_MULTIPRESS_H

#include <stdbool.h>

#define PMP_GAP_MS   500    /* from one release to the next press, at most */
#define PMP_HOLD_MS  700    /* a press held longer isn't a tap (power menu) */

enum pmp_action { PMP_NONE, PMP_PLAYPAUSE, PMP_NEXT };

struct pmp_state {
    int count;              /* taps so far in this sequence */
    bool down;
    bool spoiled;           /* a long hold: ignore the sequence */
    long long down_at;
    long long up_at;        /* the last release */
};

static inline void pmp_reset(struct pmp_state *s)
{
    s->count = 0;
    s->down = false;
    s->spoiled = false;
    s->down_at = s->up_at = 0;
}

/* the sequence ended (no press within PMP_GAP_MS of the last release):
   what it asked for */
static inline enum pmp_action pmp_finish(struct pmp_state *s)
{
    enum pmp_action a = s->spoiled ? PMP_NONE
                      : s->count == 2 ? PMP_PLAYPAUSE
                      : s->count == 3 ? PMP_NEXT : PMP_NONE;
    pmp_reset(s);
    return a;
}

/* returns an action when this press ends an earlier, finished sequence */
static inline enum pmp_action pmp_press(struct pmp_state *s, long long t)
{
    enum pmp_action a = PMP_NONE;
    if (s->count > 0 && !s->down && t - s->up_at > PMP_GAP_MS)
        a = pmp_finish(s);
    s->down = true;
    s->down_at = t;
    return a;
}

static inline void pmp_release(struct pmp_state *s, long long t)
{
    if (!s->down)
        return;
    s->down = false;
    s->up_at = t;
    if (t - s->down_at > PMP_HOLD_MS)
        s->spoiled = true;
    s->count++;
}

/* call when time passes: the action once the sequence is over */
static inline enum pmp_action pmp_poll(struct pmp_state *s, long long now)
{
    if (s->down && now - s->down_at > PMP_HOLD_MS)
        s->spoiled = true;              /* still held: not a tap */
    if (s->count > 0 && !s->down && now - s->up_at > PMP_GAP_MS)
        return pmp_finish(s);
    return PMP_NONE;
}

/* how long to wait before pmp_poll can decide something; -1: nothing pending */
static inline int pmp_timeout(const struct pmp_state *s, long long now)
{
    if (s->down)
        return s->spoiled ? -1 : (int)(s->down_at + PMP_HOLD_MS + 1 - now);
    if (s->count == 0)
        return -1;
    long long left = s->up_at + PMP_GAP_MS + 1 - now;
    return left > 0 ? (int)left : 0;
}

#endif /* POWER_MULTIPRESS_H */
