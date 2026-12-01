#ifndef __EXTERNAL_APPS_ANDROID_H__
#define __EXTERNAL_APPS_ANDROID_H__

#include "config.h"

#if (CONFIG_PLATFORM & PLATFORM_ANDROID)

/**
 * Get the number of installed apps
 */
int android_external_apps_get_count(void);

/**
 * Get app name by index
 */
const char* android_external_apps_get_name(int index);

/**
 * Get app package name by index
 */
const char* android_external_apps_get_package_name(int index);

/**
 * Launch an app by index
 */
int android_external_apps_launch(int index);

/**
 * Open the Android Bluetooth settings screen through the Y2-aware launcher
 */
int android_bluetooth_settings_launch(void);

/**
 * Launch the Y2 stock FM activity through the component-probing Java helper.
 */
int android_fm_radio_launch(void);

/* a line in V2.5's runtime log (y2_rockbox_v99_runtime_completion_marker.txt) */
void android_marker(const char *event);

/** Tell the boot presenter that the complete Rockbox title is posted. */
void android_rockbox_title_ready(void);

/** Tell the Android route owner that the visible root menu is drawn. */
void android_rockbox_root_ready(void);

#endif

#endif
