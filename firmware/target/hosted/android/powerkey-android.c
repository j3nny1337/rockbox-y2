/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Power button multi-press on the Innioasis Y2 (power-multipress.h): twice,
 * play/pause; three times, the next track; with the screen on or off.
 *
 * Android keeps the power key to itself (it turns the screen on and off and
 * apps never see it), so a thread reads it from the kernel's input device
 * next to Android, which still gets every press. /dev/input/event* belong to
 * the input group: the firmware package's /system/etc/permissions/
 * rockbox-input.xml gives it to Rockbox (as rockbox-fm.xml does the media
 * group for the FM radio).
 *
 * The actions go into the button queue as a headset's play/pause and next
 * keys would, so they work wherever those do. A press can wake the device
 * from sleep only for a moment, so the thread holds a short wake lock while
 * a sequence is being counted.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#include <jni.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <time.h>
#include <pthread.h>
#include <linux/input.h>
#define _SYSTEM_WITH_JNI /* for getJavaEnvironment */
#include "system.h"
#include "button.h"
#include "powermgmt.h"
#include "power-multipress.h"
#include "powerkey-android.h"

extern jobject RockboxService_instance;
void android_marker(const char *event);
void wait_rockbox_ready(void);

#define MAX_DEVICES 4
#ifndef EVIOCSCLOCKID
#define EVIOCSCLOCKID _IOW('E', 0xa0, int)
#endif

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool has_power_key(int fd)
{
    unsigned char bits[KEY_MAX / 8 + 1];
    memset(bits, 0, sizeof bits);
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0)
        return false;
    return bits[KEY_POWER / 8] & (1 << (KEY_POWER % 8));
}

/* a short partial wake lock (made over JNI on this thread), so a sequence
   started from sleep can be counted to its end */
static void hold_awake(JNIEnv *env, int ms)
{
    static jobject wl;
    static jmethodID acquire;
    static bool failed;
    if (!env || failed || !RockboxService_instance)
        return;
    if (!wl)
    {
        jclass ctx = (*env)->GetObjectClass(env, RockboxService_instance);
        jmethodID gss = (*env)->GetMethodID(env, ctx, "getSystemService",
                                    "(Ljava/lang/String;)Ljava/lang/Object;");
        jstring name = (*env)->NewStringUTF(env, "power");
        jobject pm = (*env)->CallObjectMethod(env, RockboxService_instance, gss, name);
        jclass pmc = pm ? (*env)->GetObjectClass(env, pm) : NULL;
        jmethodID nwl = pmc ? (*env)->GetMethodID(env, pmc, "newWakeLock",
                    "(ILjava/lang/String;)Landroid/os/PowerManager$WakeLock;") : NULL;
        jstring tag = (*env)->NewStringUTF(env, "Rockbox power key");
        jobject lock = nwl ? (*env)->CallObjectMethod(env, pm, nwl, 1 /* PARTIAL */, tag)
                           : NULL;
        if (lock && !(*env)->ExceptionCheck(env))
        {
            jclass wc = (*env)->GetObjectClass(env, lock);
            jmethodID refc = (*env)->GetMethodID(env, wc, "setReferenceCounted", "(Z)V");
            acquire = (*env)->GetMethodID(env, wc, "acquire", "(J)V");
            if (refc && acquire)
            {
                (*env)->CallVoidMethod(env, lock, refc, JNI_FALSE);
                wl = (*env)->NewGlobalRef(env, lock);
            }
            (*env)->DeleteLocalRef(env, wc);
        }
        if ((*env)->ExceptionCheck(env))
            (*env)->ExceptionClear(env);
        if (lock) (*env)->DeleteLocalRef(env, lock);
        if (pmc)  (*env)->DeleteLocalRef(env, pmc);
        if (pm)   (*env)->DeleteLocalRef(env, pm);
        (*env)->DeleteLocalRef(env, tag);
        (*env)->DeleteLocalRef(env, name);
        (*env)->DeleteLocalRef(env, ctx);
        if (!wl)
        {
            failed = true;
            return;
        }
    }
    (*env)->CallVoidMethod(env, wl, acquire, (jlong)ms);
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
}

static void act(enum pmp_action a)
{
    if (a == PMP_NONE)
        return;
    wait_rockbox_ready();
    reset_poweroff_timer();
    button_queue_post(a == PMP_PLAYPAUSE ? BUTTON_MULTIMEDIA_PLAYPAUSE
                                         : BUTTON_MEDIA_NEXT,
                      POWERKEY_BUTTON_DATA);
    android_marker(a == PMP_PLAYPAUSE ? "PowerKey: double press: play/pause"
                                      : "PowerKey: triple press: next track");
}

static void *powerkey_thread(void *arg)
{
    (void)arg;
    struct pollfd fds[MAX_DEVICES];
    bool event_clock[MAX_DEVICES];
    int n = 0, denied = 0;
    char msg[160];

    for (int i = 0; i < 32 && n < MAX_DEVICES; i++)
    {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0)
        {
            if (errno == EACCES)
                denied++;
            continue;
        }
        if (!has_power_key(fd))
        {
            close(fd);
            continue;
        }
        /* event times on the same clock as now_ms(), when the kernel can */
        int clk = CLOCK_MONOTONIC;
        event_clock[n] = ioctl(fd, EVIOCSCLOCKID, &clk) == 0;
        char name[64] = "";
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        snprintf(msg, sizeof msg, "PowerKey: watching %s (%s)%s", path, name,
                 event_clock[n] ? "" : ", read times");
        android_marker(msg);
        fds[n].fd = fd;
        fds[n].events = POLLIN;
        n++;
    }
    if (n == 0)
    {
        snprintf(msg, sizeof msg, "PowerKey: no power key device to read "
                 "(%d denied: is Rockbox in the input group?)", denied);
        android_marker(msg);
        return NULL;
    }

    JNIEnv *env = getJavaEnvironment();     /* attaches this thread */
    struct pmp_state st;
    pmp_reset(&st);
    while (true)
    {
        int timeout = pmp_timeout(&st, now_ms());
        int r = poll(fds, n, timeout);
        if (r < 0 && errno != EINTR)
            break;
        for (int i = 0; r > 0 && i < n; i++)
        {
            if (!(fds[i].revents & POLLIN))
                continue;
            struct input_event ev[16];
            ssize_t got = read(fds[i].fd, ev, sizeof ev);
            for (int k = 0; k < (int)(got / (ssize_t)sizeof ev[0]); k++)
            {
                if (ev[k].type != EV_KEY || ev[k].code != KEY_POWER)
                    continue;
                long long t = event_clock[i]
                    ? (long long)ev[k].time.tv_sec * 1000 + ev[k].time.tv_usec / 1000
                    : now_ms();
                if (ev[k].value == 1)
                {
                    hold_awake(env, PMP_GAP_MS + PMP_HOLD_MS + 1000);
                    act(pmp_press(&st, t));
                }
                else if (ev[k].value == 0)
                    pmp_release(&st, t);
            }
        }
        act(pmp_poll(&st, now_ms()));
    }
    android_marker("PowerKey: stopped reading");
    for (int i = 0; i < n; i++)
        close(fds[i].fd);
    return NULL;
}

void powerkey_init(void)
{
    static bool started;
    if (started)
        return;
    started = true;
    pthread_t t;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &attr, powerkey_thread, NULL) != 0)
        android_marker("PowerKey: couldn't start its thread");
    pthread_attr_destroy(&attr);
}
