/***************************************************************************
 * Android volume-button long-press gesture state.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/

#ifndef ANDROID_VOLUME_LONGPRESS_H
#define ANDROID_VOLUME_LONGPRESS_H

#include <stdbool.h>

enum volume_longpress_key
{
    VOLUME_LONGPRESS_KEY_NONE = 0,
    VOLUME_LONGPRESS_KEY_UP = 1 << 0,
    VOLUME_LONGPRESS_KEY_DOWN = 1 << 1,
};

enum volume_longpress_event
{
    VOLUME_LONGPRESS_PRESS,
    VOLUME_LONGPRESS_REPEAT,
    VOLUME_LONGPRESS_RELEASE,
};

enum volume_longpress_action
{
    VOLUME_LONGPRESS_PASSTHROUGH,
    VOLUME_LONGPRESS_CONSUMED,
    VOLUME_LONGPRESS_VOLUME_UP,
    VOLUME_LONGPRESS_VOLUME_DOWN,
    VOLUME_LONGPRESS_NEXT,
    VOLUME_LONGPRESS_PREVIOUS,
};

struct volume_longpress_state
{
    unsigned pending;
    unsigned triggered;
};

void volume_longpress_reset(struct volume_longpress_state *state);

enum volume_longpress_action volume_longpress_handle(
    struct volume_longpress_state *state,
    bool enabled,
    enum volume_longpress_key key,
    enum volume_longpress_event event);

#endif /* ANDROID_VOLUME_LONGPRESS_H */
