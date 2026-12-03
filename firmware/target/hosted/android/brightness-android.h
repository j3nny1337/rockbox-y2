#ifndef BRIGHTNESS_ANDROID_H
#define BRIGHTNESS_ANDROID_H

/* Toggle Android brightness between 50% and 100% */
int android_brightness_toggle(void);

/* Get current Android brightness mode (0=50%, 1=100%) */
int android_brightness_get_mode(void);

/* Set Android brightness to a specific percentage (0-100) */
int android_brightness_set_percent(int percent);

/* Get current Android brightness as percentage (0-100) */
int android_brightness_get_percent(void);

#include <stdbool.h>

/* Hold (true) or release (false) a screen wake lock: keeps the display on
 * past Android's screen timeout. Used by the lyrics view. */
/* who wants the screen kept on */
#define KEEP_SCREEN_LYRICS 1u
#define KEEP_SCREEN_PLUGIN 2u
void android_keep_screen_on_for(unsigned holder, bool on);
void android_keep_screen_on(bool on);          /* the lyrics view's */

#endif /* BRIGHTNESS_ANDROID_H */ 