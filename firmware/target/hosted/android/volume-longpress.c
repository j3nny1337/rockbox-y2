/***************************************************************************
 * Android volume-button long-press gesture state.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/

#include "volume-longpress.h"

void volume_longpress_reset(struct volume_longpress_state *state)
{
    state->pending = VOLUME_LONGPRESS_KEY_NONE;
    state->triggered = VOLUME_LONGPRESS_KEY_NONE;
}

enum volume_longpress_action volume_longpress_handle(
    struct volume_longpress_state *state,
    bool enabled,
    enum volume_longpress_key key,
    enum volume_longpress_event event)
{
    if (key != VOLUME_LONGPRESS_KEY_UP
            && key != VOLUME_LONGPRESS_KEY_DOWN)
        return VOLUME_LONGPRESS_PASSTHROUGH;

    if (!enabled)
    {
        /* Do not retain a half-finished gesture if the setting changes. */
        volume_longpress_reset(state);
        return VOLUME_LONGPRESS_PASSTHROUGH;
    }

    switch (event)
    {
        case VOLUME_LONGPRESS_PRESS:
            /* A duplicate down event must not re-arm an already-triggered
             * hold, otherwise a later repeat could skip a second track. */
            if (!(state->pending & key))
            {
                state->pending |= key;
                state->triggered &= ~key;
            }
            return VOLUME_LONGPRESS_CONSUMED;

        case VOLUME_LONGPRESS_REPEAT:
            if ((state->pending & key) && !(state->triggered & key))
            {
                state->triggered |= key;
                return key == VOLUME_LONGPRESS_KEY_UP
                        ? VOLUME_LONGPRESS_NEXT
                        : VOLUME_LONGPRESS_PREVIOUS;
            }
            return VOLUME_LONGPRESS_CONSUMED;

        case VOLUME_LONGPRESS_RELEASE:
            if (state->pending & key)
            {
                enum volume_longpress_action action;
                action = state->triggered & key
                        ? VOLUME_LONGPRESS_CONSUMED
                        : (key == VOLUME_LONGPRESS_KEY_UP
                            ? VOLUME_LONGPRESS_VOLUME_UP
                            : VOLUME_LONGPRESS_VOLUME_DOWN);
                state->pending &= ~key;
                state->triggered &= ~key;
                return action;
            }
            return VOLUME_LONGPRESS_CONSUMED;
    }

    return VOLUME_LONGPRESS_CONSUMED;
}
