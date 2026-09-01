package org.rockbox;

import android.content.ContentResolver;
import android.content.Context;
import android.provider.Settings;

/**
 * Keeps Stock's key-vibration and key-sound switches independent from Rockbox.
 *
 * MediaTek input policy reads the global haptic and sound-effect settings
 * before Rockbox receives each wheel key. Rockbox must therefore suppress
 * those vendor paths while its activity is foreground. The Stock values and
 * an active-suppression journal live in SettingsProvider, not Activity memory,
 * so a forced power-off cannot lose either Stock choice. Write ordering makes
 * every interruption safe: save Stock, arm the journal, then suppress;
 * restore Stock, verify, then disarm the journal.
 */
public final class Y2WheelHapticIsolation {
    private static final String STOCK_VALUE_KEY =
            "y2_rockbox_saved_stock_haptic";
    private static final String STOCK_SOUND_VALUE_KEY =
            "y2_rockbox_saved_stock_sound_effects";
    private static final String SUPPRESSION_ACTIVE_KEY =
            "y2_rockbox_haptic_suppression_active";

    private Y2WheelHapticIsolation() {
    }

    public static synchronized boolean enterRockbox(
            Context context, String reason) {
        ContentResolver resolver = context.getContentResolver();
        try {
            int currentHaptic = normalized(Settings.System.getInt(
                    resolver, Settings.System.HAPTIC_FEEDBACK_ENABLED, 1));
            int currentSound = normalized(Settings.System.getInt(
                    resolver, Settings.System.SOUND_EFFECTS_ENABLED, 1));
            int savedHaptic = Settings.System.getInt(
                    resolver, STOCK_VALUE_KEY, -1);
            int savedSound = Settings.System.getInt(
                    resolver, STOCK_SOUND_VALUE_KEY, -1);
            boolean activeBefore = Settings.System.getInt(
                    resolver, SUPPRESSION_ACTIVE_KEY, 0) == 1;
            boolean recoveredHaptic = activeBefore
                    && isBooleanValue(savedHaptic);
            boolean recoveredSound = activeBefore
                    && isBooleanValue(savedSound);
            int stockHaptic = recoveredHaptic ? savedHaptic : currentHaptic;
            int stockSound = recoveredSound ? savedSound : currentSound;

            boolean savedHapticWrite = Settings.System.putInt(
                    resolver, STOCK_VALUE_KEY, stockHaptic);
            int savedHapticObserved = Settings.System.getInt(
                    resolver, STOCK_VALUE_KEY, -1);
            boolean savedSoundWrite = Settings.System.putInt(
                    resolver, STOCK_SOUND_VALUE_KEY, stockSound);
            int savedSoundObserved = Settings.System.getInt(
                    resolver, STOCK_SOUND_VALUE_KEY, -1);
            if (!savedHapticWrite || savedHapticObserved != stockHaptic
                    || !savedSoundWrite || savedSoundObserved != stockSound) {
                Y2Marker.write(context,
                        "WheelIsolation:enter-rockbox save failed reason="
                        + sanitize(reason)
                        + " currentHaptic=" + currentHaptic
                        + " currentSound=" + currentSound
                        + " savedHapticBefore=" + savedHaptic
                        + " savedSoundBefore=" + savedSound
                        + " activeBefore=" + activeBefore
                        + " hapticWrote=" + savedHapticWrite
                        + " hapticObserved=" + savedHapticObserved
                        + " soundWrote=" + savedSoundWrite
                        + " soundObserved=" + savedSoundObserved);
                return false;
            }

            boolean armedWrite = Settings.System.putInt(
                    resolver, SUPPRESSION_ACTIVE_KEY, 1);
            int armedObserved = Settings.System.getInt(
                    resolver, SUPPRESSION_ACTIVE_KEY, -1);
            if (!armedWrite || armedObserved != 1) {
                Y2Marker.write(context,
                        "WheelIsolation:enter-rockbox arm failed reason="
                        + sanitize(reason)
                        + " stockHaptic=" + stockHaptic
                        + " stockSound=" + stockSound
                        + " wrote=" + armedWrite
                        + " observed=" + armedObserved);
                return false;
            }

            boolean suppressHapticWrite = Settings.System.putInt(
                    resolver, Settings.System.HAPTIC_FEEDBACK_ENABLED, 0);
            int suppressHapticObserved = Settings.System.getInt(
                    resolver, Settings.System.HAPTIC_FEEDBACK_ENABLED, -1);
            boolean suppressSoundWrite = Settings.System.putInt(
                    resolver, Settings.System.SOUND_EFFECTS_ENABLED, 0);
            int suppressSoundObserved = Settings.System.getInt(
                    resolver, Settings.System.SOUND_EFFECTS_ENABLED, -1);
            boolean suppressed = suppressHapticWrite
                    && suppressHapticObserved == 0
                    && suppressSoundWrite
                    && suppressSoundObserved == 0;
            if (!suppressed) {
                /* Fail safe: do not leave an armed journal around unless the
                 * Stock value is actually restored and observed. */
                restoreStock(context, "suppress-failed:" + sanitize(reason));
            }
            Y2Marker.write(context,
                    "WheelIsolation:enter-rockbox reason=" + sanitize(reason)
                    + " currentHaptic=" + currentHaptic
                    + " currentSound=" + currentSound
                    + " savedHapticBefore=" + savedHaptic
                    + " savedSoundBefore=" + savedSound
                    + " stockHaptic=" + stockHaptic
                    + " stockSound=" + stockSound
                    + " activeBefore=" + activeBefore
                    + " recoveredHaptic=" + recoveredHaptic
                    + " recoveredSound=" + recoveredSound
                    + " suppressHapticWrite=" + suppressHapticWrite
                    + " suppressHapticObserved=" + suppressHapticObserved
                    + " suppressSoundWrite=" + suppressSoundWrite
                    + " suppressSoundObserved=" + suppressSoundObserved
                    + " activeAfter=" + isSuppressionActive(resolver));
            return suppressed;
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "WheelIsolation:enter-rockbox failed reason="
                    + sanitize(reason), t);
            return false;
        }
    }

    public static synchronized boolean leaveRockbox(
            Context context, String reason) {
        return restoreStock(context, "leave-rockbox:" + sanitize(reason));
    }

    public static synchronized boolean enterExternalRoute(
            Context context, String route) {
        ContentResolver resolver = context.getContentResolver();
        try {
            boolean activeBefore = isSuppressionActive(resolver);
            if (activeBefore) {
                boolean restored = restoreStock(
                        context, "external-route:" + sanitize(route));
                Y2Marker.write(context,
                        "WheelIsolation:external-route recovered route="
                        + sanitize(route) + " restored=" + restored);
                return restored;
            }

            int currentHaptic = normalized(Settings.System.getInt(
                    resolver, Settings.System.HAPTIC_FEEDBACK_ENABLED, 1));
            int currentSound = normalized(Settings.System.getInt(
                    resolver, Settings.System.SOUND_EFFECTS_ENABLED, 1));
            boolean savedHapticWrite = Settings.System.putInt(
                    resolver, STOCK_VALUE_KEY, currentHaptic);
            int savedHapticObserved = Settings.System.getInt(
                    resolver, STOCK_VALUE_KEY, -1);
            boolean savedSoundWrite = Settings.System.putInt(
                    resolver, STOCK_SOUND_VALUE_KEY, currentSound);
            int savedSoundObserved = Settings.System.getInt(
                    resolver, STOCK_SOUND_VALUE_KEY, -1);
            boolean captured = savedHapticWrite
                    && savedHapticObserved == currentHaptic
                    && savedSoundWrite
                    && savedSoundObserved == currentSound;
            Y2Marker.write(context,
                    "WheelIsolation:external-route captured route="
                    + sanitize(route)
                    + " stockHaptic=" + currentHaptic
                    + " stockSound=" + currentSound
                    + " hapticWrote=" + savedHapticWrite
                    + " hapticObserved=" + savedHapticObserved
                    + " soundWrote=" + savedSoundWrite
                    + " soundObserved=" + savedSoundObserved
                    + " active=false");
            return captured;
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "WheelIsolation:external-route failed route="
                    + sanitize(route), t);
            return false;
        }
    }

    private static boolean restoreStock(Context context, String reason) {
        ContentResolver resolver = context.getContentResolver();
        try {
            boolean activeBefore = isSuppressionActive(resolver);
            int savedHaptic = Settings.System.getInt(
                    resolver, STOCK_VALUE_KEY, -1);
            int savedSound = Settings.System.getInt(
                    resolver, STOCK_SOUND_VALUE_KEY, -1);
            if (!activeBefore) {
                Y2Marker.write(context,
                        "WheelIsolation:restore not-needed reason="
                        + sanitize(reason)
                        + " savedHaptic=" + savedHaptic
                        + " savedSound=" + savedSound
                        + " activeBefore=false");
                return true;
            }
            if (!isBooleanValue(savedHaptic)) {
                Y2Marker.write(context,
                        "WheelIsolation:restore blocked reason="
                        + sanitize(reason)
                        + " savedHaptic=" + savedHaptic
                        + " savedSound=" + savedSound
                        + " activeBefore=true");
                return false;
            }

            /* Upgrade recovery: Wheel V3 could leave the haptic journal armed,
             * but it never changed SOUND_EFFECTS_ENABLED. If the new sound
             * snapshot is absent, its live value is therefore the Stock value. */
            if (!isBooleanValue(savedSound)) {
                savedSound = normalized(Settings.System.getInt(
                        resolver, Settings.System.SOUND_EFFECTS_ENABLED, 1));
                Settings.System.putInt(
                        resolver, STOCK_SOUND_VALUE_KEY, savedSound);
            }

            boolean restoreHapticWrite = Settings.System.putInt(
                    resolver, Settings.System.HAPTIC_FEEDBACK_ENABLED,
                    savedHaptic);
            int restoreHapticObserved = Settings.System.getInt(
                    resolver, Settings.System.HAPTIC_FEEDBACK_ENABLED, -1);
            boolean restoreSoundWrite = Settings.System.putInt(
                    resolver, Settings.System.SOUND_EFFECTS_ENABLED, savedSound);
            int restoreSoundObserved = Settings.System.getInt(
                    resolver, Settings.System.SOUND_EFFECTS_ENABLED, -1);
            boolean restored = restoreHapticWrite
                    && restoreHapticObserved == savedHaptic
                    && restoreSoundWrite
                    && restoreSoundObserved == savedSound;
            boolean disarmWrite = false;
            int disarmObserved = 1;
            if (restored) {
                disarmWrite = Settings.System.putInt(
                        resolver, SUPPRESSION_ACTIVE_KEY, 0);
                disarmObserved = Settings.System.getInt(
                        resolver, SUPPRESSION_ACTIVE_KEY, -1);
            }
            boolean complete = restored && disarmWrite && disarmObserved == 0;
            Y2Marker.write(context,
                    "WheelIsolation:restore reason=" + sanitize(reason)
                    + " requestedHaptic=" + savedHaptic
                    + " requestedSound=" + savedSound
                    + " restoreHapticWrite=" + restoreHapticWrite
                    + " restoreHapticObserved=" + restoreHapticObserved
                    + " restoreSoundWrite=" + restoreSoundWrite
                    + " restoreSoundObserved=" + restoreSoundObserved
                    + " disarmWrite=" + disarmWrite
                    + " disarmObserved=" + disarmObserved
                    + " activeAfter=" + isSuppressionActive(resolver)
                    + " complete=" + complete);
            return complete;
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "WheelIsolation:restore failed reason="
                    + sanitize(reason), t);
            return false;
        }
    }

    private static boolean isSuppressionActive(ContentResolver resolver) {
        return Settings.System.getInt(
                resolver, SUPPRESSION_ACTIVE_KEY, 0) == 1;
    }

    private static boolean isBooleanValue(int value) {
        return value == 0 || value == 1;
    }

    private static int normalized(int value) {
        return value == 0 ? 0 : 1;
    }

    private static String sanitize(String value) {
        if (value == null || value.length() == 0)
            return "unspecified";
        StringBuilder result = new StringBuilder();
        for (int i = 0; i < value.length() && result.length() < 80; i++) {
            char c = value.charAt(i);
            result.append(Character.isLetterOrDigit(c) || c == '-'
                    || c == '_' || c == ':' ? c : '-');
        }
        return result.length() == 0 ? "unspecified" : result.toString();
    }
}
