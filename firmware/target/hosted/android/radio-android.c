/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * FM radio on the Innioasis Y2: the MediaTek MT6627 receiver through the
 * kernel's /dev/fm (the interface MediaTek's own FM app uses, via
 * /system/lib/libfmmt6627.so), with its audio played by the MediaTek
 * "FM player" (an Android MediaPlayer on MEDIATEK://MEDIAPLAYER_PLAYERTYPE_FM,
 * as that app does), so it follows the music volume.
 *
 * /dev/fm is 0660 system:media; the firmware package gives Rockbox the media
 * group (tools/y2fw: /system/etc/permissions/rockbox-fm.xml).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 ****************************************************************************/
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <jni.h>

#define _SYSTEM_WITH_JNI /* for getJavaEnvironment */
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "debug.h"
#include "logf.h"
#include "tuner.h"
#include "power.h"
#include "external-apps-android.h"

extern jobject RockboxService_instance;

#define FM_DEV "/dev/fm"

/* MediaTek FM ioctls: _IOWR(0xf5, nr, <pointer>), the values compiled into
 * the firmware's libfmmt6627.so (MediaTek's fm.h numbering) */
#define FM_IOC(nr)            (0xC004F500u | (nr))
#define FM_IOCTL_POWERUP      FM_IOC(0)   /* struct fm_tune_parm */
#define FM_IOCTL_POWERDOWN    FM_IOC(1)   /* int32: 0 = receiver */
#define FM_IOCTL_TUNE         FM_IOC(2)   /* struct fm_tune_parm */
#define FM_IOCTL_MUTE         FM_IOC(6)   /* uint32: 1 mute */
#define FM_IOCTL_GETRSSI      FM_IOC(7)   /* int32 out: dBm */
#define FM_IOCTL_GETCHIPID    FM_IOC(10)  /* 16-bit out */
#define FM_IOCTL_GETMONOSTEREO FM_IOC(13) /* 16-bit out */
#define FM_IOCTL_ANA_SWITCH   FM_IOC(30)  /* int32: antenna */
#define FM_IOCTL_SETMONOSTEREO FM_IOC(37) /* int32 */

/* struct fm_tune_parm: what COM_pwr_up()/COM_tune() fill in */
struct fm_tune_parm {
    uint8_t  err;
    uint8_t  band;    /* 1: 87.5-108 MHz ("UE") */
    uint8_t  space;   /* 1: 100 kHz */
    uint8_t  hilo;
    uint16_t freq;    /* 100 kHz units: 1071 = 107.1 MHz */
};
#define FM_BAND_UE      1
#define FM_SPACE_100K   1

/* Values whose meaning MediaTek's headers give but the binaries don't show;
 * checked on the Y2 (docs/Y2_FIRMWARE.md, FM radio) */
#define FM_ANTENNA_HEADSET   0     /* the long antenna: the headphone cable */
#define FM_SET_MONO          1
#define FM_SET_STEREO        0
#define FM_GET_IS_STEREO(v)  ((v) == 1)

/* "tuned": a station a seek stops at. MediaTek's own seek uses a higher
 * fixed threshold and passes weak local stations by; this one is lower, and
 * the signal meter (%tr) shows the rest. */
#define TUNED_RSSI      (-95)

/* results worth checking on the player go to V2.5's runtime log */
static void fm_log(const char *fmt, ...)
{
    char line[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    DEBUGF("%s\n", line);
    android_marker(line);
}

static int fm_fd = -1;
static bool powered = false;
static bool muted = true;
static bool force_mono = false;
static int cur_freq = 0;   /* Hz */

/* ------------------------------------------------------------------------
 * Audio: MediaTek's FM player (an android.media.MediaPlayer)
 * ------------------------------------------------------------------------ */
static jobject fm_player = NULL;   /* global ref */

static bool jni_ok(JNIEnv *env)
{
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return false;
    }
    return true;
}

static void call_void(JNIEnv *env, jobject obj, const char *name)
{
    jclass c = (*env)->GetObjectClass(env, obj);
    jmethodID m = (*env)->GetMethodID(env, c, name, "()V");
    if (m)
        (*env)->CallVoidMethod(env, obj, m);
    jni_ok(env);
    (*env)->DeleteLocalRef(env, c);
}

static void fm_audio_off(void)
{
    if (!fm_player)
        return;
    JNIEnv *env = getJavaEnvironment();
    call_void(env, fm_player, "stop");
    call_void(env, fm_player, "release");
    (*env)->DeleteGlobalRef(env, fm_player);
    fm_player = NULL;
}

static bool fm_audio_on(void)
{
    if (fm_player)
        return true;
    JNIEnv *env = getJavaEnvironment();
    bool ok = false;
    jclass c = (*env)->FindClass(env, "android/media/MediaPlayer");
    if (!jni_ok(env) || !c)
        return false;
    jmethodID init = (*env)->GetMethodID(env, c, "<init>", "()V");
    jmethodID source = (*env)->GetMethodID(env, c, "setDataSource", "(Ljava/lang/String;)V");
    jmethodID stream = (*env)->GetMethodID(env, c, "setAudioStreamType", "(I)V");
    jmethodID prepare = (*env)->GetMethodID(env, c, "prepare", "()V");
    jmethodID start = (*env)->GetMethodID(env, c, "start", "()V");
    if (jni_ok(env) && init && source && stream && prepare && start) {
        jobject p = (*env)->NewObject(env, c, init);
        if (jni_ok(env) && p) {
            jstring src = (*env)->NewStringUTF(env, "MEDIATEK://MEDIAPLAYER_PLAYERTYPE_FM");
            (*env)->CallVoidMethod(env, p, source, src);
            (*env)->DeleteLocalRef(env, src);
            if (jni_ok(env)) {
                (*env)->CallVoidMethod(env, p, stream, 3 /* STREAM_MUSIC */);
                (*env)->CallVoidMethod(env, p, prepare);
                if (jni_ok(env)) {
                    (*env)->CallVoidMethod(env, p, start);
                    ok = jni_ok(env);
                }
            }
            if (ok)
                fm_player = (*env)->NewGlobalRef(env, p);
            else
                call_void(env, p, "release");
            (*env)->DeleteLocalRef(env, p);
        }
    }
    (*env)->DeleteLocalRef(env, c);
    fm_log("FMRadio:native audio player %s", ok ? "started" : "failed");
    return ok;
}

/* ------------------------------------------------------------------------
 * The receiver
 * ------------------------------------------------------------------------ */
static int fm_ioctl(unsigned long req, void *arg)
{
    if (fm_fd < 0)
        return -1;
    int r;
    do
        r = ioctl(fm_fd, req, arg);
    while (r < 0 && errno == EINTR);
    if (r < 0)
        DEBUGF("FM: ioctl %#lx failed: %s\n", req, strerror(errno));
    return r;
}

static uint16_t to_chip(int hz)
{
    return (uint16_t)((hz + 50000) / 100000);
}

static int tune(int hz, unsigned long req)
{
    struct fm_tune_parm p;
    memset(&p, 0, sizeof(p));
    p.band = FM_BAND_UE;
    p.space = FM_SPACE_100K;
    p.freq = to_chip(hz);
    int r = fm_ioctl(req, &p);
    if (r == 0)
        cur_freq = hz;
    return r;
}

static void set_mute(bool mute)
{
    uint32_t v = mute;
    muted = mute;
    fm_ioctl(FM_IOCTL_MUTE, &v);
}

static void set_mono(bool mono)
{
    int32_t v = mono ? FM_SET_MONO : FM_SET_STEREO;
    force_mono = mono;
    fm_ioctl(FM_IOCTL_SETMONOSTEREO, &v);
}

static int read_rssi(void)
{
    int32_t rssi = MT6627_RSSI_MIN;
    if (fm_ioctl(FM_IOCTL_GETRSSI, &rssi) < 0)
        return MT6627_RSSI_MIN;
    return rssi;
}

bool tuner_powered(void)
{
    return powered;
}

bool tuner_power(bool status)
{
    bool old = powered;
    if (status == powered)
        return old;

    if (status) {
        fm_fd = open(FM_DEV, O_RDWR);
        if (fm_fd < 0) {
            fm_log("FMRadio:native open %s failed: %s (uid %d, groups need media)",
                   FM_DEV, strerror(errno), (int)getuid());
            return old;
        }
        int hz = cur_freq ? cur_freq : 87500000;
        if (tune(hz, FM_IOCTL_POWERUP) < 0) {
            fm_log("FMRadio:native power up failed: %s", strerror(errno));
            close(fm_fd);
            fm_fd = -1;
            return old;
        }
        /* 32-bit buffers: MediaTek's header says 16-bit, its library passes
         * int*, so either size the kernel writes fits */
        int32_t chip = 0;
        fm_ioctl(FM_IOCTL_GETCHIPID, &chip);
        int32_t ana = FM_ANTENNA_HEADSET;
        fm_ioctl(FM_IOCTL_ANA_SWITCH, &ana);
        set_mono(force_mono);
        set_mute(true);            /* radio.c unmutes once tuned */
        powered = true;
        fm_audio_on();
        int32_t st = 0;
        fm_ioctl(FM_IOCTL_GETMONOSTEREO, &st);
        fm_log("FMRadio:native powered up chip=%#x freq=%d rssi=%d monostereo=%d",
               (unsigned)(chip & 0xffff), hz, read_rssi(), (int)st);
    } else {
        fm_audio_off();
        int32_t type = 0;
        fm_ioctl(FM_IOCTL_POWERDOWN, &type);
        close(fm_fd);
        fm_fd = -1;
        powered = false;
    }
    return old;
}

void mt6627_init(void)
{
}

int mt6627_set(int setting, int value)
{
    switch (setting)
    {
        case RADIO_SLEEP:
            tuner_power(!value);
            return 1;

        case RADIO_FREQUENCY:
            if (!powered)
                cur_freq = value;
            else
                tune(value, FM_IOCTL_TUNE);
            return 1;

        case RADIO_SCAN_FREQUENCY:
        {
            /* used by seeking: tune, let the level settle, report a station */
            if (!powered)
                return 0;
            tune(value, FM_IOCTL_TUNE);
            sleep(HZ / 25);
            int rssi = read_rssi();
            if (rssi >= TUNED_RSSI)
                fm_log("FMRadio:native seek stopped at %d rssi=%d", value, rssi);
            return rssi >= TUNED_RSSI;
        }

        case RADIO_MUTE:
            if (powered)
                set_mute(value != 0);
            else
                muted = value != 0;
            return 1;

        case RADIO_FORCE_MONO:
            if (powered)
                set_mono(value != 0);
            else
                force_mono = value != 0;
            return 1;

#ifdef HAVE_RADIO_REGION
        case RADIO_REGION:
            /* the chip's 87.5-108 MHz band covers every region but Japan's
             * low end; the region's step is applied by radio.c */
            return 1;
#endif
        default:
            return -1;
    }
}

int mt6627_get(int setting)
{
    switch (setting)
    {
        case RADIO_PRESENT:
            return access(FM_DEV, F_OK) == 0;

        case RADIO_TUNED:
            return powered && read_rssi() >= TUNED_RSSI;

        case RADIO_STEREO:
        {
            int32_t v = 0;     /* see GETCHIPID in tuner_power() */
            if (!powered || force_mono || fm_ioctl(FM_IOCTL_GETMONOSTEREO, &v) < 0)
                return 0;
            return FM_GET_IS_STEREO(v & 0xffff);
        }

        case RADIO_RSSI:
            return powered ? read_rssi() : MT6627_RSSI_MIN;
        case RADIO_RSSI_MIN:
            return MT6627_RSSI_MIN;
        case RADIO_RSSI_MAX:
            return MT6627_RSSI_MAX;

        default:
            return -1;
    }
}
