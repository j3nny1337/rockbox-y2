/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Based upon code (C) 2002 by Björn Stenberg
 * Copyright (C) 2011 by Thomas Jarosch
 * Copyright (C) 2018 by Marcin Bukat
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
#include <time.h>
#include <sys/time.h>
#if !defined(WIN32)
#include <sys/ioctl.h>
#if !defined(__APPLE__)
#include <linux/rtc.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#include <stdbool.h>
#endif
#include <stdio.h>

#include "config.h"

#ifdef __ANDROID__
#include <jni.h>
#define _SYSTEM_WITH_JNI
#include "system-target.h"
extern jclass RockboxService_class;
extern jobject RockboxService_instance;

static void android_rtc_report(JNIEnv *env, const char *stage,
                               const char *value)
{
    if (!env || !RockboxService_class || !RockboxService_instance)
        return;

    jmethodID method = (*env)->GetMethodID(
        env, RockboxService_class, "reportTimeBridge",
        "(Ljava/lang/String;Ljava/lang/String;)V");
    if (!method || (*env)->ExceptionCheck(env))
    {
        if ((*env)->ExceptionCheck(env))
            (*env)->ExceptionClear(env);
        return;
    }

    jstring java_stage = (*env)->NewStringUTF(env, stage ? stage : "unknown");
    jstring java_value = (*env)->NewStringUTF(env, value ? value : "");
    if (java_stage && java_value && !(*env)->ExceptionCheck(env))
        (*env)->CallVoidMethod(env, RockboxService_instance, method,
                               java_stage, java_value);
    if (java_stage)
        (*env)->DeleteLocalRef(env, java_stage);
    if (java_value)
        (*env)->DeleteLocalRef(env, java_value);
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
}

static int android_rtc_write_datetime(const struct tm *tm)
{
    JNIEnv *env = getJavaEnvironment();
    if (!env || !RockboxService_class || !RockboxService_instance)
        return -1;

    char value[32];
    snprintf(value, sizeof(value), "%04d%02d%02d.%02d%02d%02d",
             tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
             tm->tm_hour, tm->tm_min, tm->tm_sec);
    android_rtc_report(env, "native-entry", value);

    jmethodID method = (*env)->GetMethodID(
        env, RockboxService_class, "setSystemTime",
        "(Ljava/lang/String;)Z");
    if (!method || (*env)->ExceptionCheck(env))
        goto failure;

    jstring date = (*env)->NewStringUTF(env, value);
    if (!date || (*env)->ExceptionCheck(env))
        goto failure;

    jboolean changed = (*env)->CallBooleanMethod(
        env, RockboxService_instance, method, date);
    (*env)->DeleteLocalRef(env, date);
    if ((*env)->ExceptionCheck(env))
        goto failure;

    return changed == JNI_TRUE ? 0 : -1;

failure:
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
    android_rtc_report(env, "native-jni-failure", value);
    return -1;
}
#endif

void rtc_init(void)
{
  tzset();
}

int rtc_read_datetime(struct tm *tm)
{
    time_t now = time(NULL);
    *tm = *localtime(&now);

    return 0;
}

int rtc_write_datetime(const struct tm *tm)
{
#if defined(__ANDROID__)
    return android_rtc_write_datetime(tm);
#elif !defined(WIN32) && !defined(__APPLE__)
    struct timeval tv;
    struct tm *tm_time;

    tv.tv_sec = mktime((struct tm *)tm);
    tv.tv_usec = 0;

    if ((int)tv.tv_sec == -1)
        return -1;

    /* set system clock */
    settimeofday(&tv, NULL);

    /* hw clock stores time in UTC */
    time_t now = time(NULL);
    tm_time = gmtime(&now);

    /* Try to write the HW RTC, if present. */
    int rtc = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
    if (rtc > 0) {
        ioctl(rtc, RTC_SET_TIME, (struct rtc_time *)tm_time);
        close(rtc);
    }
#else
    (void)(*tm);
#endif
    return 0;
}

#if defined(HAVE_RTC_ALARM) && !defined(SIMULATOR)
void rtc_set_alarm(int h, int m)
{
    struct rtc_time tm;
    long sec;

    int rtc = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
    if (rtc < 0)
        return;

    /* Get RTC time */
    ioctl(rtc, RTC_RD_TIME, &tm);

    /* Convert to seconds into the GMT day.  Can be negative! */
    sec = h * 3600 + m * 60 + timezone;
    h = sec / 3600;
    sec -= h * 3600;
    m = sec / 60;

    /* Handle negative or positive wraps */
    while (m < 0) {
        m += 60;
        h--;
    }
    while (m > 59) {
        m -= 60;
        h++;
    }
    while (h < 0) {
        h += 24;
	tm.tm_mday--;
    }
    while (h > 23) {
        h -= 24;
	tm.tm_mday++;
    }

    /* Update the struct */
    tm.tm_sec = 0;
    tm.tm_hour = h;
    tm.tm_min = m;

    ioctl(rtc, RTC_ALM_SET, &tm);
    close(rtc);
}

void rtc_get_alarm(int *h, int *m)
{
    struct rtc_time tm;
    long sec;

    int rtc = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
    if (rtc < 0)
        return;

    ioctl(rtc, RTC_ALM_READ, &tm);
    close(rtc);

    /* Convert RTC from UTC to local time zone.. */
    sec = (tm.tm_min * 60) + (tm.tm_hour * 3600) - timezone;

    /* Handle wrapping and negative offsets */
    *h = (sec / 3600);
    sec -= *h * 3600;
    *m = sec / 60;

    while (*m < 0) {
        *m = *m + 60;
        *h = *h - 1;
    }
    while (*m > 59) {
        *m = *m - 60;
        *h = *h + 1;
    }
    while (*h < 0) {
        *h = *h + 24;
    }
    while (*h > 23) {
        *h = *h - 24;
    }
}

void rtc_enable_alarm(bool enable)
{
    int rtc = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
    if (rtc < 0)
        return;

    ioctl(rtc, enable ? RTC_AIE_ON : RTC_AIE_OFF, NULL);
    close(rtc);

    /* XXX Note that this may or may not work; Linux may need to be suspended
       or shut down in a special way to keep the RTC alarm active */
}

/* Returns true if alarm was the reason we started up */
bool rtc_check_alarm_started(bool release_alarm)
{
    int rtc = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
    if (rtc < 0)
        return false;

    /* XXX There is no generic way of determining wakeup reason.  Will
       likely need a target-specific hook. */

    /* Disable alarm if requested */
    if (release_alarm)
        ioctl(rtc, RTC_AIE_OFF, NULL);

    close(rtc);
    return false;
}

/* See if we received an alarm. */
bool rtc_check_alarm_flag(void)
{
    struct rtc_wkalrm alrm;

    int rtc = open("/dev/rtc0", O_WRONLY | O_CLOEXEC);
    if (rtc < 0)
        return false;

    alrm.pending = 0;
    /* XXX Documented as "mostly useless on Linux" except with EFI RTCs
       Will likely need a target-specific hook. */
    ioctl(rtc, RTC_WKALM_RD, &alrm);
    close(rtc);

    return alrm.pending;
}

#endif /* HAVE_RTC_ALARM */
