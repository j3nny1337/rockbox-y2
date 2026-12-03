/* Power button multi-press on the Innioasis Y2: see powerkey-android.c */
#ifndef POWERKEY_ANDROID_H
#define POWERKEY_ANDROID_H

/* button data on the play/pause and next keys it posts, so a screen that
   gives the play key its own meaning (the recorder) can tell them apart */
#define POWERKEY_BUTTON_DATA 0x504b     /* "PK" */

void powerkey_init(void);

#endif
