/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2010 Thomas Martitz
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

package org.rockbox;

import java.util.Arrays;
import org.rockbox.Helper.Logger;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothProfile;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;
import android.view.KeyEvent;

public class RockboxPCM extends AudioTrack 
{
    private static final int streamtype = AudioManager.STREAM_MUSIC;
    private static final int samplerate = 44100;
    /* should be CHANNEL_OUT_STEREO in 2.0 and above */
    private static final int channels = 
            AudioFormat.CHANNEL_OUT_STEREO;
    private static final int encoding = 
            AudioFormat.ENCODING_PCM_16BIT;
    private AudioManager audiomanager;
    private RockboxService rbservice;
    private byte[] raw_data;
    private static volatile RockboxPCM currentInstance;
    private BroadcastReceiver routeReceiver;
    private boolean lastA2dpConnected;

    private int refillmark;
    private int maxstreamvolume;
    private int setstreamvolume = -1;
    private int lastObservedStreamVolume = -1;
    static final String ACTION_SLEEP_VOLUME_HOLD =
            "org.rockbox.action.Y2_SLEEP_VOLUME_HOLD";
    private static final String EXTRA_BOOT_ID = "boot_id";
    private static final String EXTRA_KEYCODE = "keycode";
    private static final long SLEEP_HOLD_SIGNAL_WINDOW_MS = 5000L;
    private int sleepPendingBaseVolume = -1;
    private int sleepPendingVolume = -1;
    private int sleepPendingKeyCode = KeyEvent.KEYCODE_UNKNOWN;
    private long sleepPendingAtMs;
    private float minpcmvolume;
    private float curpcmvolume = 0;
    private float pcmrange;

    /* 8k is plenty, but some devices may have a higher minimum.
     * 8k represents 125ms of audio */
    private static final int chunkSize =
        Math.max(8<<10, getMinBufferSize(samplerate, channels, encoding));
    Streamer streamer;

    public RockboxPCM()
    {
        super(streamtype, samplerate,  channels, encoding,
                chunkSize, AudioTrack.MODE_STREAM);

        streamer = new Streamer(chunkSize);
        streamer.start();
        raw_data = new byte[chunkSize]; /* in shorts */
        Arrays.fill(raw_data, (byte) 0);

        /* find cleaner way to get context? */
        rbservice = RockboxService.getInstance();
        audiomanager =
            (AudioManager) rbservice.getSystemService(Context.AUDIO_SERVICE);
        maxstreamvolume = audiomanager.getStreamMaxVolume(streamtype);
        lastObservedStreamVolume = audiomanager.getStreamVolume(streamtype);

        minpcmvolume = getMinVolume();
        pcmrange = getMaxVolume() - minpcmvolume;

        setupVolumeHandler();
        postVolume(audiomanager.getStreamVolume(streamtype));
        currentInstance = this;
        setupBluetoothRouteHandler();
        refreshBluetoothRoute("pcm-created");
    }

    public static void refreshBluetoothRoute(String reason)
    {
        RockboxPCM pcm = currentInstance;
        if (pcm == null)
        {
            RockboxService service = RockboxService.getInstance();
            if (service != null)
                Y2Marker.write(service, "BluetoothAudio:route skipped reason="
                        + reason + " pcm=null");
            return;
        }
        pcm.refreshBluetoothRouteInternal(reason);
    }

    private void setupBluetoothRouteHandler()
    {
        routeReceiver = new BroadcastReceiver()
        {
            @Override
            public void onReceive(Context context, Intent intent)
            {
                String action = intent == null ? "null" : intent.getAction();
                int state = intent == null ? -1 : intent.getIntExtra(
                        BluetoothProfile.EXTRA_STATE, -1);
                Y2Marker.write(rbservice, "BluetoothAudio:broadcast action="
                        + action + " state=" + state);
                refreshBluetoothRoute("broadcast:" + action);
            }
        };

        IntentFilter filter = new IntentFilter();
        filter.addAction("android.bluetooth.a2dp.profile.action.CONNECTION_STATE_CHANGED");
        filter.addAction("android.bluetooth.a2dp.action.CONNECTION_STATE_CHANGED");
        filter.addAction("android.bluetooth.a2dp.action.SINK_STATE_CHANGED");
        filter.addAction(BluetoothAdapter.ACTION_CONNECTION_STATE_CHANGED);
        filter.addAction(BluetoothAdapter.ACTION_STATE_CHANGED);
        filter.addAction(Intent.ACTION_HEADSET_PLUG);
        try
        {
            rbservice.registerReceiver(routeReceiver, filter);
        }
        catch (Throwable t)
        {
            Y2Marker.write(rbservice,
                    "BluetoothAudio:receiver registration failed", t);
        }
    }

    private synchronized void refreshBluetoothRouteInternal(String reason)
    {
        try
        {
            BluetoothAdapter adapter = BluetoothAdapter.getDefaultAdapter();
            int a2dpProfileState = adapter == null
                    ? BluetoothProfile.STATE_DISCONNECTED
                    : adapter.getProfileConnectionState(BluetoothProfile.A2DP);
            boolean a2dpConnected =
                    a2dpProfileState == BluetoothProfile.STATE_CONNECTED;
            boolean wasPlaying = getPlayState() == AudioTrack.PLAYSTATE_PLAYING;
            boolean routeChanged = a2dpConnected != lastA2dpConnected;

            Y2Marker.write(rbservice, "BluetoothAudio:route before reason=" + reason
                    + " adapter=" + (adapter != null)
                    + " profileState=" + a2dpProfileState
                    + " a2dpOn=" + audiomanager.isBluetoothA2dpOn()
                    + " wired=" + audiomanager.isWiredHeadsetOn()
                    + " speaker=" + audiomanager.isSpeakerphoneOn()
                    + " mode=" + audiomanager.getMode()
                    + " playing=" + wasPlaying
                    + " previousConnected=" + lastA2dpConnected
                    + " routeChanged=" + routeChanged
                    + " trackState=" + getState());

            if (a2dpConnected)
            {
                /* Android 4.4 normally switches STREAM_MUSIC automatically.
                 * This vendor build leaves an existing AudioTrack on the old
                 * output, so explicitly restore the media route and restart
                 * the track at its current PCM position. */
                audiomanager.setMode(AudioManager.MODE_NORMAL);
                audiomanager.setSpeakerphoneOn(false);
                audiomanager.setBluetoothScoOn(false);
                audiomanager.setBluetoothA2dpOn(true);
                int focus = audiomanager.requestAudioFocus(null, streamtype,
                        AudioManager.AUDIOFOCUS_GAIN);
                if (wasPlaying)
                {
                    super.pause();
                    super.play();
                    streamer.kick();
                }
                Y2Marker.write(rbservice,
                        "BluetoothAudio:route refresh applied reason=" + reason
                        + " focus=" + focus + " restarted=" + wasPlaying);
            }
            else if (lastA2dpConnected || audiomanager.isBluetoothA2dpOn())
            {
                /* The Y2 vendor policy can leave the old A2DP output selected
                 * after a disconnect. Explicitly release it, then restart an
                 * active AudioTrack at the same PCM position so Android can
                 * choose the connected wired output (or normal local output). */
                audiomanager.setMode(AudioManager.MODE_NORMAL);
                audiomanager.setBluetoothScoOn(false);
                audiomanager.setBluetoothA2dpOn(false);
                if (wasPlaying)
                {
                    super.pause();
                    super.play();
                    streamer.kick();
                }
                Y2Marker.write(rbservice,
                        "BluetoothAudio:wired fallback applied reason=" + reason
                        + " restarted=" + wasPlaying
                        + " wired=" + audiomanager.isWiredHeadsetOn());
            }

            lastA2dpConnected = a2dpConnected;

            Y2Marker.write(rbservice, "BluetoothAudio:route after reason=" + reason
                    + " profileState=" + a2dpProfileState
                    + " a2dpOn=" + audiomanager.isBluetoothA2dpOn()
                    + " wired=" + audiomanager.isWiredHeadsetOn()
                    + " speaker=" + audiomanager.isSpeakerphoneOn()
                    + " mode=" + audiomanager.getMode()
                    + " connected=" + a2dpConnected
                    + " playState=" + getPlayState());
        }
        catch (Throwable t)
        {
            Y2Marker.write(rbservice,
                    "BluetoothAudio:route refresh failed reason=" + reason, t);
        }
    }

    /**
     * This class does the actual playback work. Its run() method
     * continuously writes data to the AudioTrack. This operation blocks
     * and should therefore be run on its own thread.
     */
    private class Streamer extends Thread
    {
        byte[] buffer;
        private boolean quit = false;

        Streamer(int bufsize)
        {
            super("audio thread");
            buffer = new byte[bufsize];
        }

        @Override
        public void run()
        {
            /* THREAD_PRIORITY_URGENT_AUDIO can only be specified via
             * setThreadPriority(), and not via thread.setPriority(). This is
             * also how the android's HandlerThread class implements it */
            Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO);
            while (!quit)
            {
                switch(getPlayState())
                {
                    case PLAYSTATE_PLAYING:
                        nativeWrite(buffer, buffer.length);
                        break;
                    case PLAYSTATE_PAUSED:
                    case PLAYSTATE_STOPPED:
                    {
                        synchronized (this)
                        {
                            try
                            {
                                wait();
                            }
                            catch (InterruptedException e) { e.printStackTrace(); }
                            break;
                        }
                    }
                }
            }
        }

        synchronized void quit()
        {
            quit = true;
            notify();
        }

        synchronized void kick()
        {
            notify();
        }

        void quitAndJoin()
        {
            while(true)
            {
                try
                {
                    quit();
                    join();
                    return;
                }
                catch (InterruptedException e) { }
            }
        }
    }

    private native void postVolumeChangedEvent(int volume);

    private void postVolume(int volume)
    {
        int rbvolume = ((maxstreamvolume - volume) * -99) /
            maxstreamvolume;
        Logger.d("java:postVolumeChangedEvent, avol "+volume+" rbvol "+rbvolume);
        postVolumeChangedEvent(rbvolume);
    }
    
    private void setupVolumeHandler()
    {
        BroadcastReceiver broadcastReceiver = new BroadcastReceiver()
        {
            @Override
            public void onReceive(Context context, Intent intent)
            {
                if (intent != null && ACTION_SLEEP_VOLUME_HOLD.equals(
                        intent.getAction()))
                {
                    handleSleepVolumeHoldSignal(intent);
                    return;
                }
                int streamType = intent.getIntExtra(
                    "android.media.EXTRA_VOLUME_STREAM_TYPE", -1);
                int volume = intent.getIntExtra(
                    "android.media.EXTRA_VOLUME_STREAM_VALUE", -1);
                int previousVolume = intent.getIntExtra(
                    "android.media.EXTRA_PREV_VOLUME_STREAM_VALUE",
                    lastObservedStreamVolume);

                if (streamType == RockboxPCM.streamtype &&
                    volume != -1 &&
                    volume != setstreamvolume &&
                    rbservice.isRockboxRunning())
                {
                    lastObservedStreamVolume = volume;
                    rememberSleepVolumeChange(previousVolume, volume);
                    postVolume(volume);
                }
                else if (streamType == RockboxPCM.streamtype && volume != -1)
                {
                    lastObservedStreamVolume = volume;
                }
            }
        };

        /* at startup, change the internal rockbox volume to what the global
           android music stream volume is */
        int volume = audiomanager.getStreamVolume(streamtype);
        int rbvolume = ((maxstreamvolume - volume) * -99) / maxstreamvolume;
        postVolumeChangedEvent(rbvolume);

        /* We're relying on internal API's here,
           this can break in the future! */
        IntentFilter filter = new IntentFilter(
                "android.media.VOLUME_CHANGED_ACTION");
        filter.addAction(ACTION_SLEEP_VOLUME_HOLD);
        rbservice.registerReceiver(broadcastReceiver, filter);
    }

    private boolean isSleepVolumeHoldEligible()
    {
        try
        {
            PowerManager power = (PowerManager)
                    rbservice.getSystemService(Context.POWER_SERVICE);
            return power != null && !power.isScreenOn()
                    && rbservice.isRockboxRunning()
                    && getPlayState() == AudioTrack.PLAYSTATE_PLAYING
                    && Y2BootState.isCurrentFirmwareRoute(
                            rbservice, Y2BootState.BOOT_ROCKBOX)
                    && RockboxFramebuffer.isVolumeLongPressSkipEnabled();
        }
        catch (Throwable t)
        {
            clearSleepPendingVolume();
            Y2Marker.write(rbservice,
                    "SleepVolumeLongPress:eligibility failed", t);
            return false;
        }
    }

    private void rememberSleepVolumeChange(int previousVolume, int volume)
    {
        if (!isSleepVolumeHoldEligible() || previousVolume < 0
                || previousVolume > maxstreamvolume || volume == previousVolume)
        {
            clearSleepPendingVolume();
            return;
        }
        sleepPendingBaseVolume = previousVolume;
        sleepPendingVolume = volume;
        sleepPendingKeyCode = volume > previousVolume
                ? KeyEvent.KEYCODE_VOLUME_UP : KeyEvent.KEYCODE_VOLUME_DOWN;
        sleepPendingAtMs = SystemClock.uptimeMillis();
        Y2Marker.write(rbservice,
                "SleepVolumeLongPress:armed keyCode=" + sleepPendingKeyCode
                + " base=" + sleepPendingBaseVolume
                + " volume=" + sleepPendingVolume);
    }

    static boolean receiveSleepVolumeHoldSignal(Context context, Intent intent)
    {
        RockboxPCM pcm = currentInstance;
        if (pcm == null)
        {
            Y2Marker.write(context,
                    "SleepVolumeLongPress:explicit receiver rejected pcm=null");
            return false;
        }
        return pcm.handleSleepVolumeHoldSignal(intent);
    }

    private boolean handleSleepVolumeHoldSignal(Intent intent)
    {
        String bootId = intent.getStringExtra(EXTRA_BOOT_ID);
        int keyCode = intent.getIntExtra(
                EXTRA_KEYCODE, KeyEvent.KEYCODE_UNKNOWN);
        long ageMs = SystemClock.uptimeMillis() - sleepPendingAtMs;
        int currentVolume = audiomanager.getStreamVolume(streamtype);
        boolean matchingPending = keyCode == sleepPendingKeyCode
                && sleepPendingBaseVolume >= 0
                && sleepPendingBaseVolume <= maxstreamvolume
                && ageMs >= 0L && ageMs <= SLEEP_HOLD_SIGNAL_WINDOW_MS;
        boolean boundaryHold = sleepPendingBaseVolume < 0
                && ((keyCode == KeyEvent.KEYCODE_VOLUME_UP
                            && currentVolume == maxstreamvolume)
                        || (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN
                            && currentVolume == 0));
        boolean accepted = bootId != null
                && bootId.equals(Y2BootState.currentBootId())
                && (keyCode == KeyEvent.KEYCODE_VOLUME_UP
                        || keyCode == KeyEvent.KEYCODE_VOLUME_DOWN)
                && (matchingPending || boundaryHold)
                && isSleepVolumeHoldEligible();
        if (!accepted)
        {
            Y2Marker.write(rbservice,
                    "SleepVolumeLongPress:signal rejected keyCode=" + keyCode
                    + " ageMs=" + ageMs
                    + " pendingKeyCode=" + sleepPendingKeyCode
                    + " pendingBase=" + sleepPendingBaseVolume
                    + " currentVolume=" + currentVolume
                    + " boundaryHold=" + boundaryHold);
            clearSleepPendingVolume();
            return false;
        }

        int baseVolume = matchingPending
                ? sleepPendingBaseVolume : currentVolume;
        int transientVolume = sleepPendingVolume;
        if (matchingPending)
        {
            setstreamvolume = baseVolume;
            lastObservedStreamVolume = baseVolume;
            audiomanager.setStreamVolume(streamtype, baseVolume, 0);
            postVolume(baseVolume);
        }
        boolean dispatched =
                RockboxFramebuffer.dispatchSleepVolumeLongPress(keyCode);
        Y2Marker.write(rbservice,
                "SleepVolumeLongPress:explicit raw-hold dispatch keyCode=" + keyCode
                + " dispatched=" + dispatched
                + " ageMs=" + ageMs
                + " volume=" + transientVolume
                + " restored=" + baseVolume
                + " boundaryHold=" + boundaryHold);
        clearSleepPendingVolume();
        return dispatched;
    }

    private void clearSleepPendingVolume()
    {
        sleepPendingBaseVolume = -1;
        sleepPendingVolume = -1;
        sleepPendingKeyCode = KeyEvent.KEYCODE_UNKNOWN;
        sleepPendingAtMs = 0L;
    }

    private int bytes2frames(int bytes) 
    {
        /* 1 sample is 2 bytes, 2 samples are 1 frame */
        return (bytes/4);
    }

    private int frames2bytes(int frames) 
    {
        /* 1 frame is 2 samples, 1 sample is 2 bytes */
        return (frames*4);
    }

    private void play_pause(boolean pause) 
    {
        RockboxService service = RockboxService.getInstance();
        if (pause)
        {
            Intent widgetUpdate = new Intent("org.rockbox.UpdateState");
            widgetUpdate.putExtra("state", "pause");
            service.sendBroadcast(widgetUpdate);
            service.stopForeground();
            pause();
        }
        else
        {
            Intent widgetUpdate = new Intent("org.rockbox.UpdateState");
            widgetUpdate.putExtra("state", "play");
            service.sendBroadcast(widgetUpdate);
            service.startForeground();
            if (getPlayState() == AudioTrack.PLAYSTATE_STOPPED)
            {
                /* need to fill with silence before starting playback */ 
                write(raw_data, 0, raw_data.length);
            }
            play();
        }
    }

    @Override
    public void play() throws IllegalStateException
    {
        refreshBluetoothRouteInternal("play");
        super.play();
        /* when stopped or paused the streamer is in a wait() state. need
         * it to wake it up */
        streamer.kick();
    }

    @Override
    public synchronized void stop() throws IllegalStateException 
    {
        /* flush pending data, but turn the volume off so it cannot be heard.
         * This is so that we don't hear old data if music is resumed very
         * quickly after (e.g. when seeking).
         */
        float old_vol = curpcmvolume; 
        try {
            setStereoVolume(0, 0);
            flush();
            super.stop();
        } catch (IllegalStateException e) {
            throw new IllegalStateException(e);
        } finally {
            setStereoVolume(old_vol, old_vol);
        }

        Intent widgetUpdate = new Intent("org.rockbox.UpdateState");
        widgetUpdate.putExtra("state", "stop");
        RockboxService.getInstance().sendBroadcast(widgetUpdate);
        RockboxService.getInstance().stopForeground();
    }

    @Override
    public void release()
    {
        if (routeReceiver != null)
        {
            try
            {
                rbservice.unregisterReceiver(routeReceiver);
            }
            catch (Throwable ignored) { }
            routeReceiver = null;
        }
        if (currentInstance == this)
            currentInstance = null;
        super.release();
        /* stop streamer if this AudioTrack is destroyed by whomever */
        streamer.quitAndJoin();
    }

    public int setStereoVolume(float leftVolume, float rightVolume)
    {
        curpcmvolume = leftVolume;
        return super.setStereoVolume(leftVolume, rightVolume);
    }

    private void set_volume(int volume)
    {
        Logger.d("java:set_volume("+volume+")");
        /* Rockbox 'volume' is 0..-990 deci-dB attenuation.
           Android streams have rather low resolution volume control,
           typically 8 or 15 steps.
           Therefore we use the pcm volume to add finer steps between
           every android stream volume step.
           It's not "real" dB, but it gives us 100 volume steps.
        */

        float fraction = 1 - (volume / -990.0f);
        int streamvolume = (int)Math.ceil(maxstreamvolume * fraction);
        if (streamvolume > 0) {
            float streamfraction = (float)streamvolume / maxstreamvolume;
            float pcmvolume =
                (fraction / streamfraction) * pcmrange + minpcmvolume;
            setStereoVolume(pcmvolume, pcmvolume);
        }

        int oldstreamvolume = audiomanager.getStreamVolume(streamtype);
        if (streamvolume != oldstreamvolume) {
            Logger.d("java:setStreamVolume("+streamvolume+")");
            setstreamvolume = streamvolume;
            audiomanager.setStreamVolume(streamtype, streamvolume, 0);
        }
    }

    public native int nativeWrite(byte[] temp, int len);
}
