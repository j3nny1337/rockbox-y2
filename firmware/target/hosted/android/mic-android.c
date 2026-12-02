/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * The Innioasis Y2's microphone (app_mic.h).
 *
 * The stock Rockbox.apk has no RECORD_AUDIO permission and ships unchanged,
 * so the org.rockbox.y2mic helper app records instead: its content provider
 * hands back the read end of a pipe carrying 16-bit mono little-endian PCM
 * (tools/y2fw/y2mic in rockbox-player). Closing the pipe stops the recording.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#include <jni.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <poll.h>
#include <string.h>
#include <sys/vfs.h>
#define _SYSTEM_WITH_JNI /* for getJavaEnvironment */
#include "system.h"
#include "app_mic.h"

extern jobject RockboxService_instance;
void android_marker(const char *event);

int app_mic_open(int rate)
{
    JNIEnv *env = getJavaEnvironment();
    if (!env || !RockboxService_instance)
        return -1;
    int fd = -1;
    char uri_text[64];
    snprintf(uri_text, sizeof uri_text,
             "content://org.rockbox.y2mic/mic?rate=%d", rate);

    jclass ctx = (*env)->GetObjectClass(env, RockboxService_instance);
    jmethodID get_resolver = (*env)->GetMethodID(env, ctx, "getContentResolver",
                                        "()Landroid/content/ContentResolver;");
    jobject resolver = (*env)->CallObjectMethod(env, RockboxService_instance,
                                                get_resolver);
    jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
    jmethodID parse = (*env)->GetStaticMethodID(env, uri_class, "parse",
                                        "(Ljava/lang/String;)Landroid/net/Uri;");
    jstring s = (*env)->NewStringUTF(env, uri_text);
    jobject uri = (*env)->CallStaticObjectMethod(env, uri_class, parse, s);
    jclass rc = (*env)->GetObjectClass(env, resolver);
    jmethodID open = (*env)->GetMethodID(env, rc, "openFileDescriptor",
        "(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;");
    jstring mode = (*env)->NewStringUTF(env, "r");
    /* starts the helper's process if needed: can take a moment */
    jobject pfd = (*env)->CallObjectMethod(env, resolver, open, uri, mode);
    if ((*env)->ExceptionCheck(env))
    {
        /* FileNotFoundException: no helper; SecurityException: refused */
        (*env)->ExceptionClear(env);
        pfd = NULL;
        android_marker("Mic: org.rockbox.y2mic didn't open the microphone");
    }
    if (pfd)
    {
        jclass pc = (*env)->GetObjectClass(env, pfd);
        jmethodID detach = (*env)->GetMethodID(env, pc, "detachFd", "()I");
        fd = (*env)->CallIntMethod(env, pfd, detach);
        if ((*env)->ExceptionCheck(env))
        {
            (*env)->ExceptionClear(env);
            fd = -1;
        }
        (*env)->DeleteLocalRef(env, pc);
        (*env)->DeleteLocalRef(env, pfd);
    }
    (*env)->DeleteLocalRef(env, mode);
    (*env)->DeleteLocalRef(env, rc);
    (*env)->DeleteLocalRef(env, uri);
    (*env)->DeleteLocalRef(env, s);
    (*env)->DeleteLocalRef(env, uri_class);
    (*env)->DeleteLocalRef(env, resolver);
    (*env)->DeleteLocalRef(env, ctx);
    if (fd >= 0)
    {
        char msg[48];
        snprintf(msg, sizeof msg, "Mic: recording at %d Hz", rate);
        android_marker(msg);
    }
    return fd;
}

int app_mic_read(int handle, int16_t *buf, int count, int timeout_ms)
{
    struct pollfd p = { .fd = handle, .events = POLLIN };
    int r = poll(&p, 1, timeout_ms);
    if (r == 0)
        return 0;
    if (r < 0)
        return errno == EINTR ? 0 : -1;
    /* whole samples only: a half one waits for its other byte */
    ssize_t n = read(handle, buf, (size_t)count * 2);
    if (n <= 0)
        return n == 0 ? -1 : (errno == EINTR || errno == EAGAIN ? 0 : -1);
    if (n & 1)
    {
        ssize_t m;
        do
            m = read(handle, (char *)buf + n, 1);
        while (m < 0 && errno == EINTR);
        if (m != 1)
            return -1;
        n++;
    }
    return n / 2;
}

void app_mic_close(int handle)
{
    if (handle >= 0)
    {
        close(handle);
        android_marker("Mic: stopped");
    }
}

int app_mic_input(void)
{
    JNIEnv *env = getJavaEnvironment();
    if (!env || !RockboxService_instance)
        return -1;
    int input = -1;
    jclass ctx = (*env)->GetObjectClass(env, RockboxService_instance);
    jmethodID get_resolver = (*env)->GetMethodID(env, ctx, "getContentResolver",
                                        "()Landroid/content/ContentResolver;");
    jobject resolver = (*env)->CallObjectMethod(env, RockboxService_instance,
                                                get_resolver);
    jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
    jmethodID parse = (*env)->GetStaticMethodID(env, uri_class, "parse",
                                        "(Ljava/lang/String;)Landroid/net/Uri;");
    jstring s = (*env)->NewStringUTF(env, "content://org.rockbox.y2mic/input");
    jobject uri = (*env)->CallStaticObjectMethod(env, uri_class, parse, s);
    jclass rc = (*env)->GetObjectClass(env, resolver);
    jmethodID get_type = (*env)->GetMethodID(env, rc, "getType",
                                        "(Landroid/net/Uri;)Ljava/lang/String;");
    jstring type = (*env)->CallObjectMethod(env, resolver, get_type, uri);
    if ((*env)->ExceptionCheck(env))
    {
        (*env)->ExceptionClear(env);
        type = NULL;
    }
    if (type)
    {
        const char *t = (*env)->GetStringUTFChars(env, type, NULL);
        if (t)
        {
            input = !strcmp(t, "headset") ? APP_MIC_HEADSET
                  : !strcmp(t, "builtin") ? APP_MIC_BUILTIN : -1;
            (*env)->ReleaseStringUTFChars(env, type, t);
        }
        (*env)->DeleteLocalRef(env, type);
    }
    (*env)->DeleteLocalRef(env, rc);
    (*env)->DeleteLocalRef(env, uri);
    (*env)->DeleteLocalRef(env, s);
    (*env)->DeleteLocalRef(env, uri_class);
    (*env)->DeleteLocalRef(env, resolver);
    (*env)->DeleteLocalRef(env, ctx);
    return input;
}

long app_storage_free_kb(const char *path)
{
    struct statfs st;
    if (statfs(path, &st) != 0)
        return -1;
    return (long)((unsigned long long)st.f_bavail * st.f_bsize / 1024);
}
