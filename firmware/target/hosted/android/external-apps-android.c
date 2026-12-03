#define _SYSTEM_WITH_JNI /* for getJavaEnvironment */
#include "config.h"
#include "system.h"
#include "debug.h"
#include "external-apps-android.h"
#include "kernel.h"
#include <jni.h>
#include <string.h>
#include <stdio.h>

#if (CONFIG_PLATFORM & PLATFORM_ANDROID)

/* External references to JNI environment and service */
extern JNIEnv *env_ptr;
extern jclass RockboxService_class;
extern jobject RockboxService_instance;

/* Method IDs for Java methods */
static jmethodID android_get_external_apps_count_method = NULL;
static jmethodID android_get_external_app_name_method = NULL;
static jmethodID android_get_external_app_package_name_method = NULL;
static jmethodID android_launch_external_app_method = NULL;
static jmethodID android_launch_bluetooth_settings_method = NULL;
static jmethodID android_launch_fm_radio_method = NULL;
static jmethodID android_rockbox_title_ready_method = NULL;
static jmethodID android_rockbox_root_ready_method = NULL;

/* Get the number of installed applications */
int android_external_apps_get_count(void)
{
    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 0;
    }

    /* Get method ID if not already cached */
    if (android_get_external_apps_count_method == NULL) {
        android_get_external_apps_count_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                        "getExternalAppsCount", "()I");
        if (android_get_external_apps_count_method == NULL) {
            return 0;
        }
    }

    jint result = (*env_ptr)->CallIntMethod(env_ptr, RockboxService_instance,
                                 android_get_external_apps_count_method);

    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 0;
    }

    return (int)result;
}

/* Get app name by index */
const char* android_external_apps_get_name(int index)
{
    static char app_name_buffer[256];

    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return NULL;
    }

    /* Get method ID if not already cached */
    if (android_get_external_app_name_method == NULL) {
        android_get_external_app_name_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                        "getExternalAppName", "(I)Ljava/lang/String;");
        if (android_get_external_app_name_method == NULL) {
            return NULL;
        }
    }

    jstring result = (*env_ptr)->CallObjectMethod(env_ptr, RockboxService_instance,
                                 android_get_external_app_name_method, (jint)index);

    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return NULL;
    }

    /* Convert Java string to C string */
    if (result != NULL) {
        const char* temp = (*env_ptr)->GetStringUTFChars(env_ptr, result, NULL);
        if (temp != NULL) {
            strncpy(app_name_buffer, temp, sizeof(app_name_buffer) - 1);
            app_name_buffer[sizeof(app_name_buffer) - 1] = '\0';
            (*env_ptr)->ReleaseStringUTFChars(env_ptr, result, temp);
            return app_name_buffer;
        }
    }

    return NULL;
}

/* Get app package name by index */
const char* android_external_apps_get_package_name(int index)
{
    static char package_name_buffer[256];

    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return NULL;
    }

    /* Get method ID if not already cached */
    if (android_get_external_app_package_name_method == NULL) {
        android_get_external_app_package_name_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                        "getExternalAppPackageName", "(I)Ljava/lang/String;");
        if (android_get_external_app_package_name_method == NULL) {
            return NULL;
        }
    }

    jstring result = (*env_ptr)->CallObjectMethod(env_ptr, RockboxService_instance,
                                 android_get_external_app_package_name_method, (jint)index);

    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return NULL;
    }

    /* Convert Java string to C string */
    if (result != NULL) {
        const char* temp = (*env_ptr)->GetStringUTFChars(env_ptr, result, NULL);
        if (temp != NULL) {
            strncpy(package_name_buffer, temp, sizeof(package_name_buffer) - 1);
            package_name_buffer[sizeof(package_name_buffer) - 1] = '\0';
            (*env_ptr)->ReleaseStringUTFChars(env_ptr, result, temp);
            return package_name_buffer;
        }
    }

    return NULL;
}

/* Launch an application by index */
int android_external_apps_launch(int index)
{
    /* Check if JNI environment and service are available */
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 0;
    }

    /* This should make this a bit faster if there are many apps */
    if (android_launch_external_app_method == NULL) {
        android_launch_external_app_method = (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                                        "launchExternalApp", "(I)Z");
        if (android_launch_external_app_method == NULL) {
            return 0;
        }
    }

    jboolean result = (*env_ptr)->CallBooleanMethod(env_ptr, RockboxService_instance,
                                 android_launch_external_app_method, (jint)index);

    /* Check for exceptions */
    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 0;
    }

    return (int)result;
}

int android_bluetooth_settings_launch(void)
{
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 0;
    }

    if (android_launch_bluetooth_settings_method == NULL) {
        android_launch_bluetooth_settings_method =
            (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                    "launchBluetoothSettings", "()Z");
        if (android_launch_bluetooth_settings_method == NULL) {
            if ((*env_ptr)->ExceptionCheck(env_ptr))
                (*env_ptr)->ExceptionClear(env_ptr);
            return 0;
        }
    }

    jboolean result =
        (*env_ptr)->CallBooleanMethod(env_ptr, RockboxService_instance,
                                      android_launch_bluetooth_settings_method);

    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 0;
    }

    return result == JNI_TRUE;
}

/* Write a line to V2.5's runtime log (Y2Marker, on the storage). */
static void y2_marker(JNIEnv *env, const char *event)
{
    /* the class is looked up once and kept: a thread started from native
     * code (the power key watcher) can't find the app's classes by name */
    static jclass marker;
    static jmethodID write;
    if (!marker)
    {
        jclass c = (*env)->FindClass(env, "org/rockbox/Y2Marker");
        if (c == NULL) {
            (*env)->ExceptionClear(env);
            return;
        }
        write = (*env)->GetStaticMethodID(env, c, "write",
                                "(Landroid/content/Context;Ljava/lang/String;)V");
        if (write == NULL) {
            (*env)->ExceptionClear(env);
            (*env)->DeleteLocalRef(env, c);
            return;
        }
        marker = (*env)->NewGlobalRef(env, c);
        (*env)->DeleteLocalRef(env, c);
    }
    jstring text = (*env)->NewStringUTF(env, event);
    (*env)->CallStaticVoidMethod(env, marker, write,
                                 RockboxService_instance, text);
    (*env)->DeleteLocalRef(env, text);
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
}

void android_marker(const char *event)
{
    JNIEnv *env = getJavaEnvironment();
    if (RockboxService_instance != NULL && env != NULL)
        y2_marker(env, event);
}

/* startActivity() for pkg/cls from the Rockbox service. Returns 1 if Android
 * started it; 0 if it threw (not installed: ActivityNotFoundException; not
 * exported to other apps: SecurityException), which we can see here because
 * the start isn't deferred. */
static int start_activity(JNIEnv *env, const char *pkg, const char *cls)
{
    int ok = 0;
    jclass intent_c = (*env)->FindClass(env, "android/content/Intent");
    jclass name_c = (*env)->FindClass(env, "android/content/ComponentName");
    jclass ctx_c = (*env)->GetObjectClass(env, RockboxService_instance);
    if (intent_c && name_c && ctx_c) {
        jmethodID intent_new = (*env)->GetMethodID(env, intent_c, "<init>", "()V");
        jmethodID set_component = (*env)->GetMethodID(env, intent_c, "setComponent",
                "(Landroid/content/ComponentName;)Landroid/content/Intent;");
        jmethodID add_flags = (*env)->GetMethodID(env, intent_c, "addFlags",
                "(I)Landroid/content/Intent;");
        jmethodID name_new = (*env)->GetMethodID(env, name_c, "<init>",
                "(Ljava/lang/String;Ljava/lang/String;)V");
        jmethodID start = (*env)->GetMethodID(env, ctx_c, "startActivity",
                "(Landroid/content/Intent;)V");
        if (intent_new && set_component && add_flags && name_new && start) {
            jstring jpkg = (*env)->NewStringUTF(env, pkg);
            jstring jcls = (*env)->NewStringUTF(env, cls);
            jobject name = (*env)->NewObject(env, name_c, name_new, jpkg, jcls);
            jobject intent = (*env)->NewObject(env, intent_c, intent_new);
            if (name && intent) {
                jobject r = (*env)->CallObjectMethod(env, intent, set_component, name);
                if (r) (*env)->DeleteLocalRef(env, r);
                /* FLAG_ACTIVITY_NEW_TASK: started from a service */
                r = (*env)->CallObjectMethod(env, intent, add_flags, 0x10000000);
                if (r) (*env)->DeleteLocalRef(env, r);
                if (!(*env)->ExceptionCheck(env)) {
                    (*env)->CallVoidMethod(env, RockboxService_instance, start, intent);
                    ok = !(*env)->ExceptionCheck(env);
                }
            }
            if (intent) (*env)->DeleteLocalRef(env, intent);
            if (name) (*env)->DeleteLocalRef(env, name);
            (*env)->DeleteLocalRef(env, jcls);
            (*env)->DeleteLocalRef(env, jpkg);
        }
    }
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
    if (ctx_c) (*env)->DeleteLocalRef(env, ctx_c);
    if (name_c) (*env)->DeleteLocalRef(env, name_c);
    if (intent_c) (*env)->DeleteLocalRef(env, intent_c);
    return ok;
}

/* The FM radio. V2.5's Java launcher tries the stock Innioasis FM screen
 * first (com.innioasis.y2/com.innioasis.y1.fm.FMMainActivity). It exists, so
 * it is chosen, but it isn't exported (the stock app runs as the system user)
 * and its deferred startActivity() fails with a SecurityException that only
 * reaches the log: selecting FM radio did nothing. Start MediaTek's FM app
 * (in /system/app, MAIN/LAUNCHER, so anyone may) directly; the Java launcher
 * stays as the fallback. */
int android_fm_radio_launch(void)
{
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return 0;
    }

    static const char *const fm_apps[][2] = {
        { "com.mediatek.FMRadio", "com.mediatek.FMRadio.FMRadioActivity" },
        { "com.android.fmradio",  "com.android.fmradio.FmMainActivity" },
    };
    /* the Centre click that chose this is already released (the Y2 sends
     * it on release); give Rockbox's own key-up a moment before switching */
    sleep(HZ / 4);
    for (unsigned i = 0; i < sizeof(fm_apps) / sizeof(fm_apps[0]); i++) {
        char line[160];
        int ok = start_activity(env_ptr, fm_apps[i][0], fm_apps[i][1]);
        snprintf(line, sizeof(line), "FMRadio:native start %s/%s %s",
                 fm_apps[i][0], fm_apps[i][1], ok ? "started" : "failed");
        y2_marker(env_ptr, line);
        if (ok)
            return 1;
    }

    if (android_launch_fm_radio_method == NULL) {
        android_launch_fm_radio_method =
            (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                    "launchFMRadio", "()Z");
        if (android_launch_fm_radio_method == NULL) {
            if ((*env_ptr)->ExceptionCheck(env_ptr))
                (*env_ptr)->ExceptionClear(env_ptr);
            return 0;
        }
    }

    jboolean result =
        (*env_ptr)->CallBooleanMethod(env_ptr, RockboxService_instance,
                                      android_launch_fm_radio_method);

    if ((*env_ptr)->ExceptionCheck(env_ptr)) {
        (*env_ptr)->ExceptionClear(env_ptr);
        return 0;
    }

    return result == JNI_TRUE;
}

void android_rockbox_title_ready(void)
{
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return;
    }

    if (android_rockbox_title_ready_method == NULL) {
        android_rockbox_title_ready_method =
            (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                    "notifyRockboxTitleReady", "()V");
        if (android_rockbox_title_ready_method == NULL) {
            if ((*env_ptr)->ExceptionCheck(env_ptr))
                (*env_ptr)->ExceptionClear(env_ptr);
            return;
        }
    }

    (*env_ptr)->CallVoidMethod(env_ptr, RockboxService_instance,
                               android_rockbox_title_ready_method);
    if ((*env_ptr)->ExceptionCheck(env_ptr))
        (*env_ptr)->ExceptionClear(env_ptr);
}

void android_rockbox_root_ready(void)
{
    if (env_ptr == NULL || RockboxService_instance == NULL) {
        return;
    }

    if (android_rockbox_root_ready_method == NULL) {
        android_rockbox_root_ready_method =
            (*env_ptr)->GetMethodID(env_ptr, RockboxService_class,
                                    "notifyRockboxRootReady", "()V");
        if (android_rockbox_root_ready_method == NULL) {
            if ((*env_ptr)->ExceptionCheck(env_ptr))
                (*env_ptr)->ExceptionClear(env_ptr);
            return;
        }
    }

    (*env_ptr)->CallVoidMethod(env_ptr, RockboxService_instance,
                               android_rockbox_root_ready_method);
    if ((*env_ptr)->ExceptionCheck(env_ptr))
        (*env_ptr)->ExceptionClear(env_ptr);
}

#endif
