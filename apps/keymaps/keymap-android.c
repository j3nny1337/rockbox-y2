/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2010 Maurus Cuelenaere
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

/* Button Code Definitions for Android targets */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "config.h"
#include "action.h"
#include "button.h"
#include "settings.h"

/*
 * The format of the list is as follows
 * { Action Code,   Button code,    Prereq button code }
 * if there's no need to check the previous button's value, use BUTTON_NONE
 * Insert LAST_ITEM_IN_LIST at the end of each mapping
 */

static const struct button_mapping button_context_standard[]  = {
    { ACTION_STD_PREV,        BUTTON_DPAD_UP|BUTTON_REL,        BUTTON_NONE },
    { ACTION_STD_NEXT,        BUTTON_DPAD_DOWN|BUTTON_REL,      BUTTON_NONE },
    /* Audio skip controls for multimedia buttons outside WPS */
    { ACTION_STD_AUDIO_PREV,  BUTTON_MEDIA_PREV,                BUTTON_NONE },
    { ACTION_STD_AUDIO_NEXT,  BUTTON_MEDIA_NEXT,                BUTTON_NONE },

    { ACTION_STD_OK,          BUTTON_DPAD_CENTER,               BUTTON_NONE },
    { ACTION_STD_OK,          BUTTON_DPAD_RIGHT|BUTTON_REL,     BUTTON_NONE },
    { ACTION_STD_CANCEL,      BUTTON_BACK,                      BUTTON_NONE },
    { ACTION_STD_CANCEL,      BUTTON_BACK|BUTTON_REPEAT,        BUTTON_BACK },
    { ACTION_STD_CANCEL,      BUTTON_DPAD_LEFT|BUTTON_REL,      BUTTON_NONE },

    { ACTION_STD_MENU,        BUTTON_MENU|BUTTON_REL,           BUTTON_MENU },
    { ACTION_STD_CONTEXT,     BUTTON_MENU|BUTTON_REPEAT,        BUTTON_MENU },

    LAST_ITEM_IN_LIST
}; /* button_context_standard */

static const struct button_mapping button_context_wps[]  = {
    /* Y2: short Centre keeps play/pause while long Centre opens the Now
     * Playing context menu.  Exact prerequisites suppress the short action
     * when Centre is released after a long press.  Short physical Back/Menu
     * returns directly to the Rockbox root; holding it returns to the
     * previous browser context. */
    { ACTION_WPS_MENU,          BUTTON_BACK|BUTTON_REL,             BUTTON_BACK },
    { ACTION_WPS_BROWSE,        BUTTON_BACK|BUTTON_REPEAT,          BUTTON_BACK },
    { ACTION_WPS_PLAY,          BUTTON_DPAD_CENTER|BUTTON_REL,      BUTTON_DPAD_CENTER },
    { ACTION_WPS_CONTEXT,       BUTTON_DPAD_CENTER|BUTTON_REPEAT,   BUTTON_DPAD_CENTER },
    { ACTION_WPS_MENU,          BUTTON_MENU|BUTTON_REL,             BUTTON_MENU },
    { ACTION_WPS_CONTEXT,       BUTTON_MENU|BUTTON_REPEAT,          BUTTON_MENU },
    { ACTION_WPS_VOLUP,         BUTTON_VOL_UP,                      BUTTON_NONE },
    { ACTION_WPS_VOLUP,         BUTTON_VOL_UP|BUTTON_REPEAT,        BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,       BUTTON_VOL_DOWN,                    BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,       BUTTON_VOL_DOWN|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,       BUTTON_DPAD_UP|BUTTON_REL,          BUTTON_NONE },
    { ACTION_WPS_VOLUP,         BUTTON_DPAD_DOWN|BUTTON_REL,        BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,       BUTTON_DPAD_UP|BUTTON_REPEAT,       BUTTON_NONE },
    { ACTION_WPS_VOLUP,         BUTTON_DPAD_DOWN|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,       BUTTON_DPAD_UP,                     BUTTON_NONE },
    { ACTION_WPS_VOLUP,         BUTTON_DPAD_DOWN,                   BUTTON_NONE },
    { ACTION_WPS_SEEKFWD,       BUTTON_DPAD_RIGHT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_WPS_SEEKBACK,      BUTTON_DPAD_LEFT|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,      BUTTON_DPAD_RIGHT|BUTTON_REL,       BUTTON_DPAD_RIGHT|BUTTON_REPEAT },
    { ACTION_WPS_STOPSEEK,      BUTTON_DPAD_LEFT|BUTTON_REL,        BUTTON_DPAD_LEFT|BUTTON_REPEAT },
    { ACTION_WPS_SKIPNEXT,      BUTTON_DPAD_RIGHT|BUTTON_REL,       BUTTON_DPAD_RIGHT },
    { ACTION_WPS_SKIPPREV,      BUTTON_DPAD_LEFT|BUTTON_REL,        BUTTON_DPAD_LEFT },
    { ACTION_WPS_SEEKFWD,       BUTTON_MEDIA_NEXT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_WPS_SEEKBACK,      BUTTON_MEDIA_PREV|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,      BUTTON_MEDIA_NEXT,                  BUTTON_MEDIA_NEXT|BUTTON_REPEAT },
    { ACTION_WPS_STOPSEEK,      BUTTON_MEDIA_PREV,                  BUTTON_MEDIA_PREV|BUTTON_REPEAT },
    { ACTION_WPS_SKIPNEXT,      BUTTON_MEDIA_NEXT,                  BUTTON_NONE },
    { ACTION_WPS_SKIPPREV,      BUTTON_MEDIA_PREV,                  BUTTON_NONE },

    LAST_ITEM_IN_LIST
}; /* button_context_wps */

static const struct button_mapping button_context_list[]  = {
#ifdef HAVE_VOLUME_IN_LIST
    { ACTION_LIST_VOLUP,        BUTTON_VOL_UP|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_LIST_VOLUP,        BUTTON_VOL_UP,                  BUTTON_NONE },
    { ACTION_LIST_VOLDOWN,      BUTTON_VOL_DOWN,                BUTTON_NONE },
    { ACTION_LIST_VOLDOWN,      BUTTON_VOL_DOWN|BUTTON_REPEAT,  BUTTON_NONE },
#endif
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_list */

static const struct button_mapping button_context_tree[]  = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST)
}; /* button_context_tree */

static const struct button_mapping button_context_listtree_scroll_with_combo[]  = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_TREE),
};

static const struct button_mapping button_context_listtree_scroll_without_combo[]  = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_TREE),
};

static const struct button_mapping button_context_settings[]  = {
    { ACTION_SETTINGS_INC,          BUTTON_DPAD_RIGHT|BUTTON_REL,   BUTTON_NONE },
    { ACTION_SETTINGS_DEC,          BUTTON_DPAD_LEFT|BUTTON_REL,    BUTTON_NONE },
    { ACTION_STD_OK,                BUTTON_DPAD_CENTER,             BUTTON_NONE },
    { ACTION_STD_CANCEL,            BUTTON_BACK,                    BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_settings */

static const struct button_mapping button_context_settings_right_is_inc[]  = {

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_settingsgraphical */

static const struct button_mapping button_context_yesno[]  = {
    { ACTION_YESNO_ACCEPT,  BUTTON_DPAD_CENTER,  BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_settings_yesno */

static const struct button_mapping button_context_colorchooser[]  = {
    /* D-pad up/down for slider navigation */
    { ACTION_STD_PREV,             BUTTON_DPAD_UP|BUTTON_REL,        BUTTON_NONE },
    { ACTION_STD_NEXT,             BUTTON_DPAD_DOWN|BUTTON_REL,      BUTTON_NONE },
    /* Center button toggles adjustment mode */
    { ACTION_SETTINGS_SET,         BUTTON_DPAD_CENTER|BUTTON_REL,    BUTTON_NONE },
    /* Volume buttons for direct adjustment */
    { ACTION_SETTINGS_INC,         BUTTON_VOL_UP,                    BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,   BUTTON_VOL_UP|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_SETTINGS_DEC,         BUTTON_VOL_DOWN,                  BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,   BUTTON_VOL_DOWN|BUTTON_REPEAT,    BUTTON_NONE },
    /* D-pad up/down also for direct adjustment */
    { ACTION_SETTINGS_INC,         BUTTON_DPAD_UP,                   BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,   BUTTON_DPAD_UP|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_SETTINGS_DEC,         BUTTON_DPAD_DOWN,                 BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,   BUTTON_DPAD_DOWN|BUTTON_REPEAT,   BUTTON_NONE },
    /* Accept and cancel */
    { ACTION_STD_OK,               BUTTON_DPAD_RIGHT|BUTTON_REL,     BUTTON_NONE },
    { ACTION_STD_CANCEL,           BUTTON_BACK,                      BUTTON_NONE },

    LAST_ITEM_IN_LIST
}; /* button_context_colorchooser */

static const struct button_mapping button_context_eq[]  = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_SETTINGS),
}; /* button_context_eq */

/** Bookmark Screen **/
static const struct button_mapping button_context_bmark[]  = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST),
}; /* button_context_bmark */

static const struct button_mapping button_context_time[]  = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_SETTINGS),
}; /* button_context_time */

static const struct button_mapping button_context_quickscreen[]  = {
    { ACTION_STD_CANCEL, BUTTON_BACK|BUTTON_REL,        BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_quickscreen */

static const struct button_mapping button_context_pitchscreen[]  = {

    { ACTION_PS_INC_SMALL, BUTTON_DPAD_RIGHT|BUTTON_REL,  BUTTON_NONE },
    { ACTION_PS_DEC_SMALL, BUTTON_DPAD_LEFT|BUTTON_REL,   BUTTON_NONE },
    { ACTION_PS_EXIT,      BUTTON_BACK,                   BUTTON_NONE },

    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_pitchcreen */


/* Y2 radio (apps/radio/radio.c, ANDROID_PAD). The Y2's buttons (its touch
 * key device, checked with adb): wheel = DPAD_UP/DOWN, Prev/Next =
 * DPAD_LEFT/RIGHT, Centre = ENTER, Menu = BACK, Play = PLAY_PAUSE.
 *  wheel           seek to the previous/next station (one per click; clicks
 *                  while a seek runs are absorbed, so it never runs on)
 *  Prev/Next       previous/next favourite; held: tune in steps
 *  Centre          make the station a favourite, or not (ACTION_FM_FREEZE
 *                  is the favourite action there); held: the radio menu
 *  Back            leave, the radio playing; held: the favourites list
 *  Play/Pause      reaches radio.c as a multimedia button: mute
 * Headphone/Bluetooth remotes' media Next/Prev do the same as Next/Prev. */
static const struct button_mapping button_context_radio[]  = {
    { ACTION_STD_NEXTREPEAT,   BUTTON_DPAD_DOWN|BUTTON_REL,       BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT,   BUTTON_DPAD_DOWN|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_STD_PREVREPEAT,   BUTTON_DPAD_UP|BUTTON_REL,         BUTTON_NONE },
    { ACTION_STD_PREVREPEAT,   BUTTON_DPAD_UP|BUTTON_REPEAT,      BUTTON_NONE },
    { ACTION_NONE,             BUTTON_DPAD_DOWN,                  BUTTON_NONE },
    { ACTION_NONE,             BUTTON_DPAD_UP,                    BUTTON_NONE },
    { ACTION_STD_NEXT,         BUTTON_DPAD_RIGHT|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_STD_PREV,         BUTTON_DPAD_LEFT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_FM_NEXT_PRESET,   BUTTON_DPAD_RIGHT|BUTTON_REL,      BUTTON_DPAD_RIGHT },
    { ACTION_FM_PREV_PRESET,   BUTTON_DPAD_LEFT|BUTTON_REL,       BUTTON_DPAD_LEFT },
    { ACTION_NONE,             BUTTON_DPAD_RIGHT|BUTTON_REL,      BUTTON_NONE },
    { ACTION_NONE,             BUTTON_DPAD_LEFT|BUTTON_REL,       BUTTON_NONE },
    { ACTION_NONE,             BUTTON_DPAD_RIGHT,                 BUTTON_NONE },
    { ACTION_NONE,             BUTTON_DPAD_LEFT,                  BUTTON_NONE },
    { ACTION_STD_NEXT,         BUTTON_MEDIA_NEXT|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_STD_PREV,         BUTTON_MEDIA_PREV|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_NONE,             BUTTON_MEDIA_NEXT,                 BUTTON_MEDIA_NEXT|BUTTON_REPEAT },
    { ACTION_NONE,             BUTTON_MEDIA_PREV,                 BUTTON_MEDIA_PREV|BUTTON_REPEAT },
    { ACTION_FM_NEXT_PRESET,   BUTTON_MEDIA_NEXT,                 BUTTON_NONE },
    { ACTION_FM_PREV_PRESET,   BUTTON_MEDIA_PREV,                 BUTTON_NONE },
    { ACTION_FM_FREEZE,        BUTTON_DPAD_CENTER|BUTTON_REL,     BUTTON_DPAD_CENTER },
    { ACTION_FM_MENU,          BUTTON_DPAD_CENTER|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_FM_EXIT,          BUTTON_BACK|BUTTON_REL,            BUTTON_BACK },
    { ACTION_FM_PRESET,        BUTTON_BACK|BUTTON_REPEAT,         BUTTON_BACK },
    { ACTION_FM_EXIT,          BUTTON_MENU|BUTTON_REL,            BUTTON_MENU },
    { ACTION_FM_MENU,          BUTTON_MENU|BUTTON_REPEAT,         BUTTON_MENU },
    { ACTION_SETTINGS_INC,     BUTTON_VOL_UP,                     BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT, BUTTON_VOL_UP|BUTTON_REPEAT,     BUTTON_NONE },
    { ACTION_SETTINGS_DEC,     BUTTON_VOL_DOWN,                   BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT, BUTTON_VOL_DOWN|BUTTON_REPEAT,   BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
}; /* button_context_radio */

const struct button_mapping* target_get_context_mapping(int context)
{
    switch (context)
    {
        case CONTEXT_STD:
            return button_context_standard;
        case CONTEXT_WPS:
            return button_context_wps;

        case CONTEXT_LIST:
            return button_context_list;
        case CONTEXT_MAINMENU:
        case CONTEXT_TREE:
            if (global_settings.hold_lr_for_scroll_in_list)
                return button_context_listtree_scroll_without_combo;
            else
                return button_context_listtree_scroll_with_combo;
        case CONTEXT_CUSTOM|CONTEXT_TREE:
            return button_context_tree;

        case CONTEXT_SETTINGS:
            return button_context_settings;
        case CONTEXT_CUSTOM|CONTEXT_SETTINGS:
        case CONTEXT_SETTINGS_RECTRIGGER:
            return button_context_settings_right_is_inc;

        case CONTEXT_SETTINGS_COLOURCHOOSER:
            return button_context_colorchooser;
        case CONTEXT_SETTINGS_EQ:
            return button_context_eq;

        case CONTEXT_SETTINGS_TIME:
            return button_context_time;

        case CONTEXT_FM:
            return button_context_radio;
        case CONTEXT_BOOKMARKSCREEN:
            return button_context_bmark;
        case CONTEXT_QUICKSCREEN:
            return button_context_quickscreen;
        case CONTEXT_PITCHSCREEN:
            return button_context_pitchscreen;
    }
    return button_context_standard;
}
