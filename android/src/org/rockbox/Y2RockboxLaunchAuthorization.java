package org.rockbox;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.os.SystemClock;

/**
 * Binder-backed authorization for an explicit Rockbox route handoff.
 *
 * Android 4.4's MODE_MULTI_PROCESS SharedPreferences implementation can miss
 * or overwrite writes made a few milliseconds apart by :route and the newly
 * created Rockbox process.  The existing boot-route ContentProvider is a
 * single Binder-owned mailbox, so it provides deterministic ordering without
 * trusting a cross-process preference cache.
 */
public final class Y2RockboxLaunchAuthorization {
    private static final long AUTHORIZATION_MAX_AGE_MS = 15000L;
    private static String processBootId = "";
    private static String processReason = "";

    private Y2RockboxLaunchAuthorization() {
    }

    public static synchronized boolean arm(Context context, String reason) {
        String bootId = Y2BootState.currentBootId();
        if (bootId.length() == 0)
            return false;
        try {
            ContentValues values = new ContentValues();
            values.put(Y2BootRouteProvider.PROTOCOL_VERSION,
                    Y2BootRouteProvider.EXPECTED_PROTOCOL_VERSION);
            values.put(Y2BootRouteProvider.BOOT_ID, bootId);
            values.put(Y2BootRouteProvider.ROUTE, Y2BootState.BOOT_ROCKBOX);
            values.put(Y2BootRouteProvider.AUTHORIZED, "1");
            values.put(Y2BootRouteProvider.REASON, sanitizeReason(reason));
            if (context.getContentResolver().insert(
                    Y2BootRouteProvider.ROCKBOX_LAUNCH_URI, values) == null) {
                return false;
            }
            processBootId = bootId;
            processReason = sanitizeReason(reason);
            Y2Marker.write(context,
                    "RockboxLaunchAuthorization:armed reason=" + processReason
                    + " transport=binder-provider");
            return true;
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "RockboxLaunchAuthorization:arm failed reason=" + reason, t);
            return false;
        }
    }

    public static synchronized boolean adopt(Context context, String reason) {
        String currentBootId = Y2BootState.currentBootId();
        if (currentBootId.length() == 0)
            return false;
        if (currentBootId.equals(processBootId))
            return true;

        Cursor cursor = null;
        try {
            cursor = context.getContentResolver().query(
                    Y2BootRouteProvider.ROCKBOX_LAUNCH_URI,
                    null, null, null, null);
            if (cursor == null || !cursor.moveToFirst())
                return false;
            String protocol = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.PROTOCOL_VERSION));
            String bootId = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.BOOT_ID));
            String route = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.ROUTE));
            String authorized = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.AUTHORIZED));
            long authorizedAt = cursor.getLong(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.AUTHORIZED_ELAPSED_MS));
            String armedReason = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.REASON));
            long now = SystemClock.elapsedRealtime();
            long age = now >= authorizedAt ? now - authorizedAt : Long.MAX_VALUE;
            boolean valid = Y2BootRouteProvider.EXPECTED_PROTOCOL_VERSION.equals(
                    protocol)
                    && currentBootId.equals(bootId)
                    && Y2BootState.BOOT_ROCKBOX.equals(route)
                    && "1".equals(authorized)
                    && age <= AUTHORIZATION_MAX_AGE_MS;
            Y2Marker.write(context,
                    "RockboxLaunchAuthorization:adopt "
                    + (valid ? "accepted" : "rejected")
                    + " request=" + sanitizeReason(reason)
                    + " armedReason=" + armedReason
                    + " ageMs=" + age
                    + " transport=binder-provider");
            if (!valid)
                return false;
            processBootId = currentBootId;
            processReason = armedReason == null ? "" : armedReason;
            return true;
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "RockboxLaunchAuthorization:adopt failed reason=" + reason, t);
            return false;
        } finally {
            if (cursor != null)
                cursor.close();
        }
    }

    public static synchronized boolean isCurrentProcessAuthorized() {
        String currentBootId = Y2BootState.currentBootId();
        return currentBootId.length() > 0 && currentBootId.equals(processBootId);
    }

    public static synchronized String getProcessReason() {
        return processReason;
    }

    public static synchronized void clear(Context context, String reason) {
        processBootId = "";
        processReason = "";
        try {
            context.getContentResolver().delete(
                    Y2BootRouteProvider.ROCKBOX_LAUNCH_URI, null, null);
            Y2Marker.write(context,
                    "RockboxLaunchAuthorization:cleared reason="
                    + sanitizeReason(reason));
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "RockboxLaunchAuthorization:clear failed reason=" + reason, t);
        }
    }

    private static String sanitizeReason(String reason) {
        if (reason == null || reason.length() == 0)
            return "unspecified";
        StringBuilder sanitized = new StringBuilder();
        for (int i = 0; i < reason.length() && sanitized.length() < 80; i++) {
            char c = reason.charAt(i);
            sanitized.append(Character.isLetterOrDigit(c) || c == '-'
                    || c == '_' || c == ':' ? c : '-');
        }
        return sanitized.length() == 0 ? "unspecified" : sanitized.toString();
    }
}
