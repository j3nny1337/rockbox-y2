package org.rockbox;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.SharedPreferences;
import android.content.UriMatcher;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Binder;
import android.os.Process;
import android.os.SystemClock;

/**
 * Narrow Binder mailbox between Boot Settings and the root-owned save helper.
 *
 * The only writable preference is the normal boot player. Volume Up is always
 * derived as the other player and Volume Down remains Boot Settings.
 */
public final class Y2BootRouteProvider extends ContentProvider {
    public static final String AUTHORITY = "org.rockbox.y2.bootroutes";
    public static final Uri REQUEST_URI =
            Uri.parse("content://" + AUTHORITY + "/request");
    public static final Uri RESPONSE_URI =
            Uri.parse("content://" + AUTHORITY + "/response");
    public static final Uri CLOCK_REQUEST_URI =
            Uri.parse("content://" + AUTHORITY + "/clock_request");
    public static final Uri CLOCK_RESPONSE_URI =
            Uri.parse("content://" + AUTHORITY + "/clock_response");
    public static final Uri ROOT_READY_URI =
            Uri.parse("content://" + AUTHORITY + "/root_ready");
    public static final Uri TITLE_READY_URI =
            Uri.parse("content://" + AUTHORITY + "/title_ready");
    public static final Uri ROCKBOX_LAUNCH_URI =
            Uri.parse("content://" + AUTHORITY + "/rockbox_launch");
    public static final Uri ROCKBOX_USB_SESSION_URI =
            Uri.parse("content://" + AUTHORITY + "/rockbox_usb_session");
    public static final Uri USB_CLEANUP_REQUEST_URI =
            Uri.parse("content://" + AUTHORITY + "/usb_cleanup_request");
    public static final Uri USB_CLEANUP_RESPONSE_URI =
            Uri.parse("content://" + AUTHORITY + "/usb_cleanup_response");

    public static final String PROTOCOL_VERSION = "protocol_version";
    public static final String BOOT_ID = "boot_id";
    public static final String REQUEST_ID = "request_id";
    public static final String NORMAL_BOOT = "normal_boot";
    public static final String REBOOT = "reboot";
    public static final String STATUS = "status";
    public static final String CLOCK_VALUE = "clock_value";
    public static final String ROUTE = "route";
    public static final String ROOT_READY = "root_ready";
    public static final String TITLE_READY = "title_ready";
    public static final String AUTHORIZED = "authorized";
    public static final String AUTHORIZED_ELAPSED_MS = "authorized_elapsed_ms";
    public static final String READY = "ready";
    public static final String REASON = "reason";
    public static final String EXPECTED_PROTOCOL_VERSION = "3";

    private static final int REQUEST = 1;
    private static final int RESPONSE = 2;
    private static final int CLOCK_REQUEST = 3;
    private static final int CLOCK_RESPONSE = 4;
    private static final int ROOT_READY_SIGNAL = 5;
    private static final int ROCKBOX_LAUNCH_AUTHORIZATION = 6;
    private static final int ROCKBOX_USB_SESSION_AUTHORITY = 7;
    private static final int USB_CLEANUP_REQUEST = 8;
    private static final int USB_CLEANUP_RESPONSE = 9;
    private static final int TITLE_READY_SIGNAL = 10;
    private static final String REQUEST_STORE = "y2_boot_route_ipc";
    private static final String CLOCK_STORE = "y2_clock_ipc";
    private static final String ROOT_READY_STORE = "y2_bootanim_ready_ipc";
    private static final String TITLE_READY_STORE = "y2_boot_title_ready_ipc";
    private static final String ROCKBOX_LAUNCH_STORE =
            "y2_rockbox_launch_ipc";
    private static final String ROCKBOX_USB_SESSION_STORE =
            "y2_rockbox_usb_session_ipc";
    private static final String USB_CLEANUP_STORE =
            "y2_usb_cleanup_ipc";
    private static final String KIND = "kind";
    private static final String KIND_REQUEST = "request";
    private static final String KIND_RESPONSE = "response";
    private static final int SHELL_UID = 2000;

    private static final UriMatcher URI_MATCHER =
            new UriMatcher(UriMatcher.NO_MATCH);
    static {
        URI_MATCHER.addURI(AUTHORITY, "request", REQUEST);
        URI_MATCHER.addURI(AUTHORITY, "response", RESPONSE);
        URI_MATCHER.addURI(AUTHORITY, "clock_request", CLOCK_REQUEST);
        URI_MATCHER.addURI(AUTHORITY, "clock_response", CLOCK_RESPONSE);
        URI_MATCHER.addURI(AUTHORITY, "root_ready", ROOT_READY_SIGNAL);
        URI_MATCHER.addURI(AUTHORITY, "title_ready", TITLE_READY_SIGNAL);
        URI_MATCHER.addURI(
                AUTHORITY, "rockbox_launch", ROCKBOX_LAUNCH_AUTHORIZATION);
        URI_MATCHER.addURI(
                AUTHORITY, "rockbox_usb_session",
                ROCKBOX_USB_SESSION_AUTHORITY);
        URI_MATCHER.addURI(
                AUTHORITY, "usb_cleanup_request", USB_CLEANUP_REQUEST);
        URI_MATCHER.addURI(
                AUTHORITY, "usb_cleanup_response", USB_CLEANUP_RESPONSE);
    }

    private SharedPreferences requestStore;
    private SharedPreferences clockStore;
    private SharedPreferences rootReadyStore;
    private SharedPreferences titleReadyStore;
    private SharedPreferences rockboxLaunchStore;
    private SharedPreferences rockboxUsbSessionStore;
    private SharedPreferences usbCleanupStore;

    @Override
    public boolean onCreate() {
        requestStore = getContext().getSharedPreferences(REQUEST_STORE, 0);
        clockStore = getContext().getSharedPreferences(CLOCK_STORE, 0);
        rootReadyStore = getContext().getSharedPreferences(ROOT_READY_STORE, 0);
        titleReadyStore = getContext().getSharedPreferences(TITLE_READY_STORE, 0);
        rockboxLaunchStore = getContext().getSharedPreferences(
                ROCKBOX_LAUNCH_STORE, 0);
        rockboxUsbSessionStore = getContext().getSharedPreferences(
                ROCKBOX_USB_SESSION_STORE, 0);
        usbCleanupStore = getContext().getSharedPreferences(
                USB_CLEANUP_STORE, 0);
        return true;
    }

    @Override
    public synchronized Uri insert(Uri uri, ContentValues values) {
        int match = URI_MATCHER.match(uri);
        if (match == REQUEST) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String requestId = stringValue(values, REQUEST_ID);
            String normalBoot = stringValue(values, NORMAL_BOOT);
            String reboot = stringValue(values, REBOOT);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !isRequestId(requestId)
                    || !isPlayer(normalBoot)
                    || !"1".equals(reboot)) {
                throw new IllegalArgumentException(
                        "invalid normal boot request");
            }
            boolean committed = requestStore.edit().clear()
                    .putString(KIND, KIND_REQUEST)
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(REQUEST_ID, requestId)
                    .putString(NORMAL_BOOT, normalBoot)
                    .putString(REBOOT, reboot)
                    .commit();
            if (!committed)
                throw new IllegalStateException("request commit failed");
            getContext().getContentResolver().notifyChange(REQUEST_URI, null);
            return Uri.withAppendedPath(REQUEST_URI, requestId);
        }
        if (match == RESPONSE) {
            requireBrokerCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String requestId = stringValue(values, REQUEST_ID);
            String status = stringValue(values, STATUS);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !KIND_REQUEST.equals(
                            requestStore.getString(KIND, null))
                    || !isRequestId(requestId)
                    || !requestId.equals(
                            requestStore.getString(REQUEST_ID, null))
                    || !isStatus(status)) {
                throw new IllegalArgumentException(
                        "response does not match active request");
            }
            boolean committed = requestStore.edit().clear()
                    .putString(KIND, KIND_RESPONSE)
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(REQUEST_ID, requestId)
                    .putString(STATUS, status)
                    .commit();
            if (!committed)
                throw new IllegalStateException("response commit failed");
            getContext().getContentResolver().notifyChange(RESPONSE_URI, null);
            return Uri.withAppendedPath(RESPONSE_URI, requestId);
        }
        if (match == CLOCK_REQUEST) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String requestId = stringValue(values, REQUEST_ID);
            String clockValue = stringValue(values, CLOCK_VALUE);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !isRequestId(requestId)
                    || !isClockValue(clockValue)) {
                throw new IllegalArgumentException("invalid clock request");
            }
            boolean committed = clockStore.edit().clear()
                    .putString(KIND, KIND_REQUEST)
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(REQUEST_ID, requestId)
                    .putString(CLOCK_VALUE, clockValue)
                    .commit();
            if (!committed)
                throw new IllegalStateException("clock request commit failed");
            getContext().getContentResolver().notifyChange(
                    CLOCK_REQUEST_URI, null);
            return Uri.withAppendedPath(CLOCK_REQUEST_URI, requestId);
        }
        if (match == CLOCK_RESPONSE) {
            requireBrokerCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String requestId = stringValue(values, REQUEST_ID);
            String status = stringValue(values, STATUS);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !KIND_REQUEST.equals(clockStore.getString(KIND, null))
                    || !isRequestId(requestId)
                    || !requestId.equals(clockStore.getString(REQUEST_ID, null))
                    || !isStatus(status)) {
                throw new IllegalArgumentException(
                        "clock response does not match active request");
            }
            boolean committed = clockStore.edit().clear()
                    .putString(KIND, KIND_RESPONSE)
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(REQUEST_ID, requestId)
                    .putString(STATUS, status)
                    .commit();
            if (!committed)
                throw new IllegalStateException("clock response commit failed");
            getContext().getContentResolver().notifyChange(
                    CLOCK_RESPONSE_URI, null);
            return Uri.withAppendedPath(CLOCK_RESPONSE_URI, requestId);
        }
        if (match == ROOT_READY_SIGNAL) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String route = stringValue(values, ROUTE);
            String rootReady = stringValue(values, ROOT_READY);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !Y2BootState.BOOT_ROCKBOX.equals(route)
                    || !"1".equals(rootReady)) {
                throw new IllegalArgumentException("invalid root-ready signal");
            }
            boolean committed = rootReadyStore.edit().clear()
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(ROUTE, route)
                    .putString(ROOT_READY, rootReady)
                    .commit();
            if (!committed)
                throw new IllegalStateException("root-ready commit failed");
            getContext().getContentResolver().notifyChange(ROOT_READY_URI, null);
            return Uri.withAppendedPath(ROOT_READY_URI, bootId);
        }
        if (match == TITLE_READY_SIGNAL) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String route = stringValue(values, ROUTE);
            String titleReady = stringValue(values, TITLE_READY);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !Y2BootState.BOOT_ROCKBOX.equals(route)
                    || !"1".equals(titleReady)) {
                throw new IllegalArgumentException("invalid title-ready signal");
            }
            boolean committed = titleReadyStore.edit().clear()
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(ROUTE, route)
                    .putString(TITLE_READY, titleReady)
                    .commit();
            if (!committed)
                throw new IllegalStateException("title-ready commit failed");
            getContext().getContentResolver().notifyChange(TITLE_READY_URI, null);
            return Uri.withAppendedPath(TITLE_READY_URI, bootId);
        }
        if (match == ROCKBOX_LAUNCH_AUTHORIZATION) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String route = stringValue(values, ROUTE);
            String authorized = stringValue(values, AUTHORIZED);
            String reason = stringValue(values, REASON);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !Y2BootState.BOOT_ROCKBOX.equals(route)
                    || !"1".equals(authorized)
                    || !isReason(reason)) {
                throw new IllegalArgumentException(
                        "invalid Rockbox launch authorization");
            }
            long authorizedAt = SystemClock.elapsedRealtime();
            boolean committed = rockboxLaunchStore.edit().clear()
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(ROUTE, route)
                    .putString(AUTHORIZED, authorized)
                    .putLong(AUTHORIZED_ELAPSED_MS, authorizedAt)
                    .putString(REASON, reason)
                    .commit();
            if (!committed)
                throw new IllegalStateException(
                        "Rockbox launch authorization commit failed");
            getContext().getContentResolver().notifyChange(
                    ROCKBOX_LAUNCH_URI, null);
            return Uri.withAppendedPath(
                    ROCKBOX_LAUNCH_URI, Long.toString(authorizedAt));
        }
        if (match == ROCKBOX_USB_SESSION_AUTHORITY) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String route = stringValue(values, ROUTE);
            String ready = stringValue(values, READY);
            String reason = stringValue(values, REASON);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !Y2BootState.BOOT_ROCKBOX.equals(route)
                    || !"1".equals(ready)
                    || !isReason(reason)) {
                throw new IllegalArgumentException(
                        "invalid Rockbox USB session authority");
            }
            boolean committed = rockboxUsbSessionStore.edit().clear()
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(ROUTE, route)
                    .putString(READY, ready)
                    .putString(REASON, reason)
                    .commit();
            if (!committed)
                throw new IllegalStateException(
                        "Rockbox USB session authority commit failed");
            getContext().getContentResolver().notifyChange(
                    ROCKBOX_USB_SESSION_URI, null);
            return Uri.withAppendedPath(ROCKBOX_USB_SESSION_URI, bootId);
        }
        if (match == USB_CLEANUP_REQUEST) {
            requireAppCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String requestId = stringValue(values, REQUEST_ID);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !isRequestId(requestId)) {
                throw new IllegalArgumentException(
                        "invalid USB cleanup request");
            }
            boolean committed = usbCleanupStore.edit().clear()
                    .putString(KIND, KIND_REQUEST)
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(REQUEST_ID, requestId)
                    .commit();
            if (!committed)
                throw new IllegalStateException(
                        "USB cleanup request commit failed");
            getContext().getContentResolver().notifyChange(
                    USB_CLEANUP_REQUEST_URI, null);
            return Uri.withAppendedPath(
                    USB_CLEANUP_REQUEST_URI, requestId);
        }
        if (match == USB_CLEANUP_RESPONSE) {
            requireBrokerCaller();
            String protocolVersion = stringValue(values, PROTOCOL_VERSION);
            String bootId = stringValue(values, BOOT_ID);
            String requestId = stringValue(values, REQUEST_ID);
            String status = stringValue(values, STATUS);
            if (!EXPECTED_PROTOCOL_VERSION.equals(protocolVersion)
                    || !isCurrentBootId(bootId)
                    || !KIND_REQUEST.equals(
                            usbCleanupStore.getString(KIND, null))
                    || !isRequestId(requestId)
                    || !requestId.equals(
                            usbCleanupStore.getString(REQUEST_ID, null))
                    || !isStatus(status)) {
                throw new IllegalArgumentException(
                        "USB cleanup response does not match active request");
            }
            boolean committed = usbCleanupStore.edit().clear()
                    .putString(KIND, KIND_RESPONSE)
                    .putString(PROTOCOL_VERSION, protocolVersion)
                    .putString(BOOT_ID, bootId)
                    .putString(REQUEST_ID, requestId)
                    .putString(STATUS, status)
                    .commit();
            if (!committed)
                throw new IllegalStateException(
                        "USB cleanup response commit failed");
            getContext().getContentResolver().notifyChange(
                    USB_CLEANUP_RESPONSE_URI, null);
            return Uri.withAppendedPath(
                    USB_CLEANUP_RESPONSE_URI, requestId);
        }
        throw new IllegalArgumentException("unsupported URI " + uri);
    }

    @Override
    public synchronized Cursor query(Uri uri, String[] projection,
            String selection, String[] selectionArgs, String sortOrder) {
        int match = URI_MATCHER.match(uri);
        if (match == REQUEST) {
            requireBrokerCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, REQUEST_ID, NORMAL_BOOT, REBOOT
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if (KIND_REQUEST.equals(requestStore.getString(KIND, null))) {
                cursor.addRow(new Object[] {
                    requestStore.getString(PROTOCOL_VERSION, null),
                    requestStore.getString(BOOT_ID, null),
                    requestStore.getString(REQUEST_ID, null),
                    requestStore.getString(NORMAL_BOOT, null),
                    requestStore.getString(REBOOT, null)
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), REQUEST_URI);
            return cursor;
        }
        if (match == RESPONSE) {
            requireAppCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, REQUEST_ID, STATUS
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if (KIND_RESPONSE.equals(requestStore.getString(KIND, null))) {
                cursor.addRow(new Object[] {
                    requestStore.getString(PROTOCOL_VERSION, null),
                    requestStore.getString(BOOT_ID, null),
                    requestStore.getString(REQUEST_ID, null),
                    requestStore.getString(STATUS, null)
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), RESPONSE_URI);
            return cursor;
        }
        if (match == CLOCK_REQUEST) {
            requireBrokerCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, REQUEST_ID, CLOCK_VALUE
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if (KIND_REQUEST.equals(clockStore.getString(KIND, null))) {
                cursor.addRow(new Object[] {
                    clockStore.getString(PROTOCOL_VERSION, null),
                    clockStore.getString(BOOT_ID, null),
                    clockStore.getString(REQUEST_ID, null),
                    clockStore.getString(CLOCK_VALUE, null)
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), CLOCK_REQUEST_URI);
            return cursor;
        }
        if (match == CLOCK_RESPONSE) {
            requireAppCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, REQUEST_ID, STATUS
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if (KIND_RESPONSE.equals(clockStore.getString(KIND, null))) {
                cursor.addRow(new Object[] {
                    clockStore.getString(PROTOCOL_VERSION, null),
                    clockStore.getString(BOOT_ID, null),
                    clockStore.getString(REQUEST_ID, null),
                    clockStore.getString(STATUS, null)
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), CLOCK_RESPONSE_URI);
            return cursor;
        }
        if (match == ROOT_READY_SIGNAL) {
            requireBrokerCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, ROUTE, ROOT_READY
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if ("1".equals(rootReadyStore.getString(ROOT_READY, null))) {
                cursor.addRow(new Object[] {
                    rootReadyStore.getString(PROTOCOL_VERSION, null),
                    rootReadyStore.getString(BOOT_ID, null),
                    rootReadyStore.getString(ROUTE, null),
                    rootReadyStore.getString(ROOT_READY, null)
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), ROOT_READY_URI);
            return cursor;
        }
        if (match == TITLE_READY_SIGNAL) {
            requireBrokerCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, ROUTE, TITLE_READY, ROOT_READY
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            String titleBootId = titleReadyStore.getString(BOOT_ID, null);
            String rootBootId = rootReadyStore.getString(BOOT_ID, null);
            boolean titleReady = "1".equals(
                    titleReadyStore.getString(TITLE_READY, null))
                    && isCurrentBootId(titleBootId);
            boolean rootReady = "1".equals(
                    rootReadyStore.getString(ROOT_READY, null))
                    && isCurrentBootId(rootBootId);
            if (titleReady || rootReady) {
                cursor.addRow(new Object[] {
                    EXPECTED_PROTOCOL_VERSION,
                    titleReady ? titleBootId : rootBootId,
                    Y2BootState.BOOT_ROCKBOX,
                    titleReady ? "1" : "0",
                    rootReady ? "1" : "0"
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), TITLE_READY_URI);
            return cursor;
        }
        if (match == ROCKBOX_LAUNCH_AUTHORIZATION) {
            requireAppCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, ROUTE, AUTHORIZED,
                AUTHORIZED_ELAPSED_MS, REASON
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            String bootId = rockboxLaunchStore.getString(BOOT_ID, null);
            if ("1".equals(rockboxLaunchStore.getString(AUTHORIZED, null))
                    && isCurrentBootId(bootId)) {
                cursor.addRow(new Object[] {
                    rockboxLaunchStore.getString(PROTOCOL_VERSION, null),
                    bootId,
                    rockboxLaunchStore.getString(ROUTE, null),
                    rockboxLaunchStore.getString(AUTHORIZED, null),
                    Long.valueOf(rockboxLaunchStore.getLong(
                            AUTHORIZED_ELAPSED_MS, 0L)),
                    rockboxLaunchStore.getString(REASON, null)
                });
            }
            cursor.setNotificationUri(
                    getContext().getContentResolver(), ROCKBOX_LAUNCH_URI);
            return cursor;
        }
        if (match == ROCKBOX_USB_SESSION_AUTHORITY) {
            requireAppCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, ROUTE, READY, REASON
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            String bootId = rockboxUsbSessionStore.getString(BOOT_ID, null);
            if ("1".equals(rockboxUsbSessionStore.getString(READY, null))
                    && isCurrentBootId(bootId)) {
                cursor.addRow(new Object[] {
                    rockboxUsbSessionStore.getString(PROTOCOL_VERSION, null),
                    bootId,
                    rockboxUsbSessionStore.getString(ROUTE, null),
                    rockboxUsbSessionStore.getString(READY, null),
                    rockboxUsbSessionStore.getString(REASON, null)
                });
            }
            cursor.setNotificationUri(getContext().getContentResolver(),
                    ROCKBOX_USB_SESSION_URI);
            return cursor;
        }
        if (match == USB_CLEANUP_REQUEST) {
            requireBrokerCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, REQUEST_ID
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if (KIND_REQUEST.equals(usbCleanupStore.getString(KIND, null))) {
                cursor.addRow(new Object[] {
                    usbCleanupStore.getString(PROTOCOL_VERSION, null),
                    usbCleanupStore.getString(BOOT_ID, null),
                    usbCleanupStore.getString(REQUEST_ID, null)
                });
            }
            cursor.setNotificationUri(getContext().getContentResolver(),
                    USB_CLEANUP_REQUEST_URI);
            return cursor;
        }
        if (match == USB_CLEANUP_RESPONSE) {
            requireAppCaller();
            String[] columns = {
                PROTOCOL_VERSION, BOOT_ID, REQUEST_ID, STATUS
            };
            MatrixCursor cursor = new MatrixCursor(columns);
            if (KIND_RESPONSE.equals(usbCleanupStore.getString(KIND, null))) {
                cursor.addRow(new Object[] {
                    usbCleanupStore.getString(PROTOCOL_VERSION, null),
                    usbCleanupStore.getString(BOOT_ID, null),
                    usbCleanupStore.getString(REQUEST_ID, null),
                    usbCleanupStore.getString(STATUS, null)
                });
            }
            cursor.setNotificationUri(getContext().getContentResolver(),
                    USB_CLEANUP_RESPONSE_URI);
            return cursor;
        }
        throw new IllegalArgumentException("unsupported URI " + uri);
    }

    @Override
    public synchronized int delete(Uri uri, String selection,
            String[] selectionArgs) {
        int match = URI_MATCHER.match(uri);
        SharedPreferences store;
        if (match == REQUEST) {
            requireAppOrBrokerCaller();
            if (!KIND_REQUEST.equals(requestStore.getString(KIND, null)))
                return 0;
            store = requestStore;
        } else if (match == RESPONSE) {
            requireAppCaller();
            if (!KIND_RESPONSE.equals(requestStore.getString(KIND, null)))
                return 0;
            store = requestStore;
        } else if (match == CLOCK_REQUEST) {
            requireAppOrBrokerCaller();
            if (!KIND_REQUEST.equals(clockStore.getString(KIND, null)))
                return 0;
            store = clockStore;
        } else if (match == CLOCK_RESPONSE) {
            requireAppCaller();
            if (!KIND_RESPONSE.equals(clockStore.getString(KIND, null)))
                return 0;
            store = clockStore;
        } else if (match == ROOT_READY_SIGNAL) {
            requireAppOrBrokerCaller();
            if (!"1".equals(rootReadyStore.getString(ROOT_READY, null)))
                return 0;
            store = rootReadyStore;
        } else if (match == TITLE_READY_SIGNAL) {
            requireAppOrBrokerCaller();
            if (!"1".equals(titleReadyStore.getString(TITLE_READY, null)))
                return 0;
            store = titleReadyStore;
        } else if (match == ROCKBOX_LAUNCH_AUTHORIZATION) {
            requireAppCaller();
            if (!"1".equals(rockboxLaunchStore.getString(AUTHORIZED, null)))
                return 0;
            store = rockboxLaunchStore;
        } else if (match == ROCKBOX_USB_SESSION_AUTHORITY) {
            requireAppCaller();
            if (!"1".equals(rockboxUsbSessionStore.getString(READY, null)))
                return 0;
            store = rockboxUsbSessionStore;
        } else if (match == USB_CLEANUP_REQUEST) {
            requireAppOrBrokerCaller();
            if (!KIND_REQUEST.equals(usbCleanupStore.getString(KIND, null)))
                return 0;
            store = usbCleanupStore;
        } else if (match == USB_CLEANUP_RESPONSE) {
            requireAppCaller();
            if (!KIND_RESPONSE.equals(usbCleanupStore.getString(KIND, null)))
                return 0;
            store = usbCleanupStore;
        } else {
            throw new IllegalArgumentException("unsupported URI " + uri);
        }
        if (!store.edit().clear().commit())
            throw new IllegalStateException("mailbox clear failed");
        getContext().getContentResolver().notifyChange(uri, null);
        return 1;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection,
            String[] selectionArgs) {
        throw new UnsupportedOperationException("update is not supported");
    }

    @Override
    public String getType(Uri uri) {
        int match = URI_MATCHER.match(uri);
        if (match == REQUEST)
            return "vnd.android.cursor.item/vnd.rockbox.y2.normal-boot-request";
        if (match == RESPONSE)
            return "vnd.android.cursor.item/vnd.rockbox.y2.normal-boot-response";
        if (match == CLOCK_REQUEST)
            return "vnd.android.cursor.item/vnd.rockbox.y2.clock-request";
        if (match == CLOCK_RESPONSE)
            return "vnd.android.cursor.item/vnd.rockbox.y2.clock-response";
        if (match == ROOT_READY_SIGNAL)
            return "vnd.android.cursor.item/vnd.rockbox.y2.root-ready";
        if (match == TITLE_READY_SIGNAL)
            return "vnd.android.cursor.item/vnd.rockbox.y2.title-ready";
        if (match == ROCKBOX_LAUNCH_AUTHORIZATION)
            return "vnd.android.cursor.item/vnd.rockbox.y2.rockbox-launch";
        if (match == ROCKBOX_USB_SESSION_AUTHORITY)
            return "vnd.android.cursor.item/vnd.rockbox.y2.rockbox-usb-session";
        if (match == USB_CLEANUP_REQUEST)
            return "vnd.android.cursor.item/vnd.rockbox.y2.usb-cleanup-request";
        if (match == USB_CLEANUP_RESPONSE)
            return "vnd.android.cursor.item/vnd.rockbox.y2.usb-cleanup-response";
        throw new IllegalArgumentException("unsupported URI " + uri);
    }

    private void requireAppCaller() {
        if (Binder.getCallingUid() != Process.myUid())
            throw new SecurityException("Rockbox caller required");
    }

    private void requireBrokerCaller() {
        int uid = Binder.getCallingUid();
        if (uid != 0 && uid != Process.SYSTEM_UID && uid != SHELL_UID)
            throw new SecurityException("root/system/shell broker required");
    }

    private void requireAppOrBrokerCaller() {
        int uid = Binder.getCallingUid();
        if (uid != Process.myUid() && uid != 0
                && uid != Process.SYSTEM_UID && uid != SHELL_UID) {
            throw new SecurityException("Rockbox or broker caller required");
        }
    }

    private static String stringValue(ContentValues values, String key) {
        return values == null ? null : values.getAsString(key);
    }

    private static boolean isRequestId(String value) {
        if (value == null || value.length() < 1 || value.length() > 20)
            return false;
        for (int i = 0; i < value.length(); i++) {
            if (!Character.isDigit(value.charAt(i)))
                return false;
        }
        return true;
    }

    private static boolean isCurrentBootId(String value) {
        if (value == null || value.length() < 1 || value.length() > 64
                || !value.equals(Y2BootState.currentBootId())) {
            return false;
        }
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (!(Character.digit(c, 16) >= 0 || c == '-'))
                return false;
        }
        return true;
    }

    private static boolean isPlayer(String value) {
        return Y2BootState.BOOT_ROCKBOX.equals(value)
                || Y2BootState.BOOT_STOCK.equals(value);
    }

    private static boolean isStatus(String value) {
        if ("ok".equals(value))
            return true;
        if (value == null || !value.startsWith("error-")
                || value.length() > 64) {
            return false;
        }
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (!(Character.isLetterOrDigit(c) || c == '-'))
                return false;
        }
        return true;
    }

    private static boolean isClockValue(String value) {
        if (value == null || value.length() != 15 || value.charAt(8) != '.')
            return false;
        for (int i = 0; i < value.length(); i++) {
            if (i != 8 && !Character.isDigit(value.charAt(i)))
                return false;
        }
        return true;
    }

    private static boolean isReason(String value) {
        if (value == null || value.length() < 1 || value.length() > 80)
            return false;
        for (int i = 0; i < value.length(); i++) {
            char c = value.charAt(i);
            if (!(Character.isLetterOrDigit(c) || c == '-'
                    || c == '_' || c == ':')) {
                return false;
            }
        }
        return true;
    }
}
