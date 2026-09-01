package org.rockbox;

/**
 * Classifies Android music-stream volume broadcasts while the display is off.
 * Android does not deliver the Y2 volume-key repeats to Rockbox's foreground
 * framebuffer in that state, but it does emit one broadcast for each hardware
 * volume step. Three same-direction steps identify a real hold without turning
 * an ordinary short press (or a quick double adjustment) into a track skip.
 */
public final class Y2SleepVolumeLongPress {
    public static final int PASS = 0;
    public static final int SKIP_UP = 1;
    public static final int SKIP_DOWN = 2;
    public static final int SUPPRESS = 3;

    private static final int REQUIRED_EVENTS = 3;
    private static final long MIN_HOLD_MS = 350;
    private static final long MAX_EVENT_GAP_MS = 700;

    private int direction;
    private int eventCount;
    private int baseVolume = -1;
    private long firstEventMs;
    private long lastEventMs;
    private boolean skipDispatched;

    public int onVolumeChange(long nowMs, int previousVolume, int volume,
                              boolean eligible) {
        int newDirection = volume > previousVolume ? 1
                : volume < previousVolume ? -1 : 0;
        if (!eligible || newDirection == 0) {
            reset();
            return PASS;
        }

        boolean continues = direction == newDirection
                && nowMs >= lastEventMs
                && nowMs - lastEventMs <= MAX_EVENT_GAP_MS;
        if (!continues) {
            direction = newDirection;
            eventCount = 1;
            baseVolume = previousVolume;
            firstEventMs = nowMs;
            lastEventMs = nowMs;
            skipDispatched = false;
            return PASS;
        }

        lastEventMs = nowMs;
        if (skipDispatched)
            return SUPPRESS;

        eventCount++;
        if (eventCount >= REQUIRED_EVENTS
                && nowMs - firstEventMs >= MIN_HOLD_MS) {
            skipDispatched = true;
            return direction > 0 ? SKIP_UP : SKIP_DOWN;
        }
        return PASS;
    }

    public int getBaseVolume() {
        return baseVolume;
    }

    public void reset() {
        direction = 0;
        eventCount = 0;
        baseVolume = -1;
        firstEventMs = 0;
        lastEventMs = 0;
        skipDispatched = false;
    }
}
