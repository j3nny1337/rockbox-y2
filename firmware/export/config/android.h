/*
 * This config file is for Rockbox as an application on Android
 */

/* We don't run on hardware directly */
#ifndef SIMULATOR
#define CONFIG_PLATFORM (PLATFORM_HOSTED|PLATFORM_ANDROID)
#endif
#define HAVE_FPU

/* For Rolo and boot loader */
#define MODEL_NUMBER 100

#define MODEL_NAME   "Rockbox"

#ifndef SIMULATOR
#define USB_NONE
#endif

/* define this if you have a colour LCD */
#define HAVE_LCD_COLOR

/* define this if you want album art for this target */
#define HAVE_ALBUMART

/* define this to enable bitmap scaling */
#define HAVE_BMP_SCALING

/* define this to enable JPEG decoding */
#define HAVE_JPEG

/* define this if you have access to the quickscreen */
#define HAVE_QUICKSCREEN

/* define this if you would like tagcache to build on this target */
#define HAVE_TAGCACHE

/* LCD dimensions
 *
 * overriden by configure for application builds */
#ifndef LCD_WIDTH
#define LCD_WIDTH  320
#endif

#ifndef LCD_HEIGHT
#define LCD_HEIGHT 480
#endif

#define LCD_DEPTH  16
#define LCD_PIXELFORMAT RGB565

#define HAVE_LCD_ENABLE

/* define this to indicate your device's keypad */
#define HAVE_TOUCHSCREEN
#define HAVE_BUTTON_DATA

/* define this if you have a real-time clock */
#define CONFIG_RTC APPLICATION

/* The number of bytes reserved for loadable codecs */
#define CODEC_SIZE 0x100000

/* The number of bytes reserved for loadable plugins.
 *
 * Hosted Android targets have enough RAM to keep PictureFlow's complete
 * visible window resident.  The historical 512 KiB allocation only held a
 * handful of decoded covers and forced visible slides to be evicted while
 * scrolling. */
#define PLUGIN_BUFFER_SIZE 0x400000

#define AB_REPEAT_ENABLE




#define HAVE_MULTIMEDIA_KEYS
#define CONFIG_KEYPAD ANDROID_PAD

/* FM radio: the MediaTek receiver through /dev/fm (radio-android.c) */
#define CONFIG_TUNER MT6627
/* its audio is an input source: switching to it starts the radio (audio_path.c) */
#define INPUT_SRC_CAPS SRC_CAP_FMRADIO

/* define this if the target has volume keys which can be used in the lists */
#define HAVE_VOLUME_IN_LIST

/* define this if the host platform can change volume outside of rockbox */
#define PLATFORM_HAS_VOLUME_CHANGE

#define HAVE_SW_TONE_CONTROLS 

#define HAVE_HEADPHONE_DETECTION

/* the Y2's microphone, for plugins (the guitar tuner): firmware/export/
 * app_mic.h. Android's AudioRecord through the org.rockbox.y2mic helper app;
 * the simulator reads a raw file instead */
#define HAVE_APP_MIC

#define CONFIG_BATTERY_MEASURE PERCENTAGE_MEASURE

#define NO_LOW_BATTERY_SHUTDOWN
/* Define this to the CPU frequency */
/*
#define CPU_FREQ 48000000
*/

#define CONFIG_LCD LCD_COWOND2

/* Define this if a programmable hotkey is mapped */
#define HAVE_HOTKEY

#define BOOTDIR "/.rockbox"

/* No special storage */
#define CONFIG_STORAGE STORAGE_HOSTFS
#define HAVE_STORAGE_FLUSH
