package org.rockbox;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;

/**
 * Boot-bound proof that native Rockbox reached a usable session.
 *
 * The launch authorization intentionally expires after a few seconds and is
 * process-local after adoption. USB export can happen much later and its
 * broadcasts run in the :route process, so readiness lives in the existing
 * single-owner Binder provider instead of cross-process SharedPreferences.
 */
public final class Y2RockboxUsbSessionAuthority {
    private Y2RockboxUsbSessionAuthority() {
    }

    public static boolean markReady(Context context, String reason) {
        String bootId = Y2BootState.currentBootId();
        if (bootId.length() == 0)
            return false;
        try {
            ContentValues values = new ContentValues();
            values.put(Y2BootRouteProvider.PROTOCOL_VERSION,
                    Y2BootRouteProvider.EXPECTED_PROTOCOL_VERSION);
            values.put(Y2BootRouteProvider.BOOT_ID, bootId);
            values.put(Y2BootRouteProvider.ROUTE, Y2BootState.BOOT_ROCKBOX);
            values.put(Y2BootRouteProvider.READY, "1");
            values.put(Y2BootRouteProvider.REASON, sanitizeReason(reason));
            boolean ready = context.getContentResolver().insert(
                    Y2BootRouteProvider.ROCKBOX_USB_SESSION_URI,
                    values) != null;
            Y2Marker.write(context,
                    "RockboxUsbSessionAuthority:mark "
                    + (ready ? "accepted" : "rejected")
                    + " reason=" + sanitizeReason(reason)
                    + " transport=binder-provider");
            return ready;
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "RockboxUsbSessionAuthority:mark failed reason=" + reason,
                    t);
            return false;
        }
    }

    public static boolean isReady(Context context) {
        String currentBootId = Y2BootState.currentBootId();
        if (currentBootId.length() == 0)
            return false;
        Cursor cursor = null;
        try {
            cursor = context.getContentResolver().query(
                    Y2BootRouteProvider.ROCKBOX_USB_SESSION_URI,
                    null, null, null, null);
            if (cursor == null || !cursor.moveToFirst())
                return false;
            String protocol = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.PROTOCOL_VERSION));
            String bootId = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.BOOT_ID));
            String route = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.ROUTE));
            String ready = cursor.getString(cursor.getColumnIndexOrThrow(
                    Y2BootRouteProvider.READY));
            return Y2BootRouteProvider.EXPECTED_PROTOCOL_VERSION.equals(
                    protocol)
                    && currentBootId.equals(bootId)
                    && Y2BootState.BOOT_ROCKBOX.equals(route)
                    && "1".equals(ready);
        } catch (Throwable t) {
            Y2Marker.write(context,
                    "RockboxUsbSessionAuthority:query failed", t);
            return false;
        } finally {
            if (cursor != null)
                cursor.close();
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
