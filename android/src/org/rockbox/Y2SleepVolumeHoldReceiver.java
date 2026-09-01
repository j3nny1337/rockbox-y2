package org.rockbox;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.os.PowerManager;

/** Explicit screen-off volume-hold endpoint used by the root input monitor. */
public final class Y2SleepVolumeHoldReceiver extends BroadcastReceiver
{
    private static final long WAKE_TIMEOUT_MS = 3000L;

    @Override
    public void onReceive(Context context, Intent intent)
    {
        if (intent == null || !RockboxPCM.ACTION_SLEEP_VOLUME_HOLD.equals(
                intent.getAction()))
            return;

        PowerManager.WakeLock wakeLock = null;
        try
        {
            PowerManager power = (PowerManager)
                    context.getSystemService(Context.POWER_SERVICE);
            if (power != null)
            {
                wakeLock = power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,
                        "Rockbox:Y2SleepVolumeHold");
                wakeLock.setReferenceCounted(false);
                wakeLock.acquire(WAKE_TIMEOUT_MS);
            }
            boolean handled = RockboxPCM.receiveSleepVolumeHoldSignal(
                    context, intent);
            Y2Marker.write(context,
                    "SleepVolumeLongPress:explicit receiver handled=" + handled);
        }
        catch (Throwable t)
        {
            Y2Marker.write(context,
                    "SleepVolumeLongPress:explicit receiver failed", t);
        }
        finally
        {
            if (wakeLock != null && wakeLock.isHeld())
                wakeLock.release();
        }
    }
}
