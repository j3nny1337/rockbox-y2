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
#define FM_IOCTL_IS_FM_POWERED_UP FM_IOC(24) /* 32-bit out: 1 on */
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

/* Checked on the Y2 with tools/y2fw/fmprobe: the antenna switch makes no
 * difference (both read the same level), and GETMONOSTEREO reads 0 on every
 * station, strong stereo ones included and with mono forced, so the stereo
 * state shown is the Force Mono setting's (not used: FM_IOCTL_GETMONOSTEREO). */
#define FM_ANTENNA_HEADSET   0     /* the long antenna: the headphone cable */
#define FM_SET_MONO          1
#define FM_SET_STEREO        0

/* "tuned": a station a seek stops at. Measured on the Y2 with headphones as
 * the aerial (tools/y2fw/fmprobe): stations -43..-68 dBm, a strong
 * station's 0.1/0.2 MHz neighbours -65..-75, empty frequencies -85..-99.
 * So: at least -80 dBm, and a peak (no weaker than 0.1 MHz either side), so
 * seeking passes the noise and a strong station's shoulders by. */
#define TUNED_RSSI      (-80)
#define TUNE_SETTLE     (HZ / 20)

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
    jmethodID wake = (*env)->GetMethodID(env, c, "setWakeMode", "(Landroid/content/Context;I)V");
    if (jni_ok(env) && init && source && stream && prepare && start && wake) {
        jobject p = (*env)->NewObject(env, c, init);
        if (jni_ok(env) && p) {
            jstring src = (*env)->NewStringUTF(env, "MEDIATEK://MEDIAPLAYER_PLAYERTYPE_FM");
            (*env)->CallVoidMethod(env, p, source, src);
            (*env)->DeleteLocalRef(env, src);
            if (jni_ok(env)) {
                /* keep the CPU up while it plays: with the screen off the
                 * Y2 would otherwise sleep and the radio stop (music doesn't,
                 * as Rockbox's own audio holds the device awake) */
                (*env)->CallVoidMethod(env, p, wake, RockboxService_instance,
                                       1 /* PowerManager.PARTIAL_WAKE_LOCK */);
                jni_ok(env);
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
    {
        /* to the Y2 log, but not a flood of them */
        static long last_logged;
        if (TIME_AFTER(current_tick, last_logged + 2*HZ))
        {
            last_logged = current_tick;
            fm_log("FMRadio:native ioctl nr %lu failed: %s", req & 0xff, strerror(errno));
        }
    }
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

/* the level now (seeking); and for the screen, at most every 100 ms (it
 * asks several times per frame: meter, signal words, "tuned") */
static long rssi_tick;
static int rssi_cached;
static int read_rssi(void)
{
    int32_t rssi = MT6627_RSSI_MIN;
    if (fm_ioctl(FM_IOCTL_GETRSSI, &rssi) < 0)
        rssi = MT6627_RSSI_MIN;
    rssi_cached = rssi;
    rssi_tick = current_tick;
    return rssi;
}
static int screen_rssi(void)
{
    if (TIME_AFTER(current_tick, rssi_tick + HZ / 10))
        read_rssi();
    return rssi_cached;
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
            int err = errno;
            /* what decides access: our groups (media = 1013), SELinux */
            gid_t groups[32];
            int n = getgroups(32, groups);
            char gl[96] = "", ctx[64] = "?", enf[4] = "?";
            for (int i = 0; i < n && strlen(gl) < sizeof(gl) - 8; i++)
                snprintf(gl + strlen(gl), sizeof(gl) - strlen(gl), "%s%d", i ? "," : "", (int)groups[i]);
            int f = open("/proc/self/attr/current", O_RDONLY);
            if (f >= 0) { int r = read(f, ctx, sizeof(ctx) - 1); ctx[r > 0 ? r : 0] = '\0'; close(f); }
            f = open("/sys/fs/selinux/enforce", O_RDONLY);
            if (f >= 0) { int r = read(f, enf, 1); enf[r > 0 ? r : 0] = '\0'; close(f); }
            fm_log("FMRadio:native open %s failed: %s uid=%d groups=%s selinux=%s enforce=%s",
                   FM_DEV, strerror(err), (int)getuid(), gl, ctx, enf);
            return old;
        }
        int hz = cur_freq ? cur_freq : 87500000;
        /* left on by another process (a Rockbox before a restart, a test
         * tool): start from off, so the chip and its audio path are ours */
        int32_t on = 0;
        if (fm_ioctl(FM_IOCTL_IS_FM_POWERED_UP, &on) == 0 && on == 1) {
            int32_t type = 0;
            fm_ioctl(FM_IOCTL_POWERDOWN, &type);
            fm_log("FMRadio:native receiver was left on: powered it down first");
        }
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
        fm_log("FMRadio:native powered down");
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
            /* used by seeking: tune, let the level settle, report a station
             * (strong enough and a peak: see TUNED_RSSI) */
            if (!powered)
                return 0;
            tune(value, FM_IOCTL_TUNE);
            sleep(TUNE_SETTLE);
            int rssi = read_rssi();
            if (rssi < TUNED_RSSI)
                return 0;
            int lo, hi;
            tune(value - 100000, FM_IOCTL_TUNE); sleep(TUNE_SETTLE); lo = read_rssi();
            tune(value + 100000, FM_IOCTL_TUNE); sleep(TUNE_SETTLE); hi = read_rssi();
            tune(value, FM_IOCTL_TUNE);
            bool peak = rssi >= lo && rssi >= hi;
            if (peak)
                fm_log("FMRadio:native seek stopped at %d rssi=%d (%d/%d either side)",
                       value, rssi, lo, hi);
            return peak;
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
            return powered && screen_rssi() >= TUNED_RSSI;

        case RADIO_STEREO:      /* the chip doesn't say (see FM_SET_MONO) */
            return powered && !force_mono;

        case RADIO_RSSI:
            return powered ? screen_rssi() : MT6627_RSSI_MIN;
        case RADIO_RSSI_MIN:
            return MT6627_RSSI_MIN;
        case RADIO_RSSI_MAX:
            return MT6627_RSSI_MAX;

        default:
            return -1;
    }
}
