#include "config.h"
#include "system.h"
#include "debug.h"
#include "brightness-android.h"
#include <jni.h>

#if (CONFIG_PLATFORM & PLATFORM_ANDROID)

/* External references to JNI environment and service */
extern JNIEnv *env_ptr;
extern jclass RockboxService_class;
extern jobject RockboxService_instance;

/* Method IDs for Java methods */
static jmethodID android_toggle_brightness_method = NULL;
static jmethodID android_get_brightness_method = NULL;
static jmethodID android_set_brightness_method = NULL;
static jmethodID android_get_brightness_percent_method = NULL;

/* Toggle Android brightness between 50% and 100% */
int android_brightness_toggle(void)
{
    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 1; /* Default to 100% if not ready */
    }
    
    /* Get method ID if not already cached */
    if (android_toggle_brightness_method == NULL) {
        android_toggle_brightness_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                        "toggleAndroidBrightness", "()I");
        if (android_toggle_brightness_method == NULL) {
            return 1; /* Default to 100% on error */
        }
    }
    
    /* Call the Java method */
    jint result = (*env_ptr)->CallIntMethod(env_ptr, RockboxService_instance, 
                                 android_toggle_brightness_method);
    
    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 1; /* Default to 100% on error */
    }
    
    return (int)result;
}

/* Get current Android brightness mode (0=50%, 1=100%) */
int android_brightness_get_mode(void)
{
    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 1; /* Default to 100% if not ready */
    }
    
    /* Get method ID if not already cached */
    if (android_get_brightness_method == NULL) {
        android_get_brightness_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                     "getAndroidBrightness", "()I");
        if (android_get_brightness_method == NULL) {
            return 1; /* Default to 100% on error */
        }
    }
    
    /* Call the Java method */
    jint result = (*env_ptr)->CallIntMethod(env_ptr, RockboxService_instance, 
                                 android_get_brightness_method);
    
    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 1; /* Default to 100% on error */
    }
    
    return (int)result;
}

/* Set Android brightness to a specific percentage (0-100) */
int android_brightness_set_percent(int percent)
{
    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return -1; /* Error if not ready */
    }
    
    /* Validate input */
    if (percent < 0 || percent > 100) {
        return -1; /* Invalid input */
    }
    
    /* Get method ID if not already cached */
    if (android_set_brightness_method == NULL) {
        android_set_brightness_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                     "setAndroidBrightnessPercent", "(I)I");
        if (android_set_brightness_method == NULL) {
            return -1; /* Error on method not found */
        }
    }
    
    /* Call the Java method */
    jint result = (*env_ptr)->CallIntMethod(env_ptr, RockboxService_instance, 
                                 android_set_brightness_method, (jint)percent);
    
    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return -1; /* Error on exception */
    }
    
    return (int)result;
}

/* Get current Android brightness as percentage (0-100) */
int android_brightness_get_percent(void)
{
    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 100; /* Default to 100% if not ready */
    }
    
    /* Get method ID if not already cached */
    if (android_get_brightness_percent_method == NULL) {
        android_get_brightness_percent_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                         "getAndroidBrightnessPercent", "()I");
        if (android_get_brightness_percent_method == NULL) {
            return 100; /* Default to 100% on error */
        }
    }
    
    /* Call the Java method */
    jint result = (*env_ptr)->CallIntMethod(env_ptr, RockboxService_instance, 
                                 android_get_brightness_percent_method);
    
    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 100; /* Default to 100% on error */
    }
    
    return (int)result;
}

/* A PowerManager screen wake lock, made once through JNI (the app has the
 * WAKE_LOCK permission; the APK itself is unchanged). ON_AFTER_RELEASE lets
 * the normal timeout start again from the release, not from the last key.
 * Held while any holder wants it (the lyrics view, a plugin such as the
 * tuner), so one letting go doesn't end another's. */
static void keep_screen_lock(bool on);

void android_keep_screen_on_for(unsigned holder, bool on)
{
    static unsigned holders;
    unsigned was = holders;
    holders = on ? holders | holder : holders & ~holder;
    if (!was != !holders)
        keep_screen_lock(holders != 0);
}

void android_keep_screen_on(bool on)
{
    android_keep_screen_on_for(KEEP_SCREEN_LYRICS, on);
}

static void keep_screen_lock(bool on)
{
    static jobject wake_lock = NULL;
    static jmethodID acquire_m = NULL, release_m = NULL;
    static bool failed = false;
    JNIEnv *e = env_ptr;

    if (failed || e == NULL || RockboxService_instance == NULL)
        return;
    if (wake_lock == NULL)
    {
        if (!on)
            return;
        jclass ctx = (*e)->FindClass(e, "android/content/Context");
        jmethodID gss = ctx ? (*e)->GetMethodID(e, ctx, "getSystemService",
                                 "(Ljava/lang/String;)Ljava/lang/Object;") : NULL;
        jstring power = (*e)->NewStringUTF(e, "power");
        jobject pm = gss ? (*e)->CallObjectMethod(e, RockboxService_instance, gss, power) : NULL;
        jclass pmc = (*e)->FindClass(e, "android/os/PowerManager");
        jmethodID nwl = pmc ? (*e)->GetMethodID(e, pmc, "newWakeLock",
                                 "(ILjava/lang/String;)Landroid/os/PowerManager$WakeLock;") : NULL;
        jstring tag = (*e)->NewStringUTF(e, "rockbox:lyrics");
        /* SCREEN_BRIGHT_WAKE_LOCK | ON_AFTER_RELEASE */
        jobject wl = (pm && nwl) ? (*e)->CallObjectMethod(e, pm, nwl, 0x0000000a | 0x20000000, tag) : NULL;
        jclass wlc = (*e)->FindClass(e, "android/os/PowerManager$WakeLock");
        jmethodID refc = wlc ? (*e)->GetMethodID(e, wlc, "setReferenceCounted", "(Z)V") : NULL;
        if (wlc)
        {
            acquire_m = (*e)->GetMethodID(e, wlc, "acquire", "()V");
            release_m = (*e)->GetMethodID(e, wlc, "release", "()V");
        }
        if ((*e)->ExceptionCheck(e) || !wl || !refc || !acquire_m || !release_m)
        {
            (*e)->ExceptionClear(e);
            failed = true;              /* never try again: no crash, no lock */
            return;
        }
        (*e)->CallVoidMethod(e, wl, refc, JNI_FALSE);
        wake_lock = (*e)->NewGlobalRef(e, wl);
        (*e)->DeleteLocalRef(e, power);
        (*e)->DeleteLocalRef(e, tag);
        (*e)->DeleteLocalRef(e, pm);
        (*e)->DeleteLocalRef(e, wl);
    }
    (*e)->CallVoidMethod(e, wake_lock, on ? acquire_m : release_m);
    if ((*e)->ExceptionCheck(e))
        (*e)->ExceptionClear(e);
}

#endif /* CONFIG_PLATFORM & PLATFORM_ANDROID */ 