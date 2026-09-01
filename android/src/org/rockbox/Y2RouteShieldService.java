package org.rockbox;

import android.app.Service;
import android.app.ActivityManager;
import android.content.Context;
import android.content.Intent;
import android.content.ComponentName;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.os.Environment;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.TextView;
import android.widget.ImageView;
import java.io.BufferedReader;
import java.io.File;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Owns the visible hand-off from Android boot/USB back to Rockbox.
 *
 * This service runs outside the native Rockbox process. A branded system window
 * remains above the stock launcher until Android has finished booting or both
 * exported storage volumes have remounted, and is removed only after Rockbox
 * posts a real framebuffer frame.
 */
public class Y2RouteShieldService extends Service {
    public static final String ACTION_BEGIN_BOOT =
            "org.rockbox.y2.ROUTE_SHIELD_BEGIN_BOOT";
    public static final String ACTION_BEGIN_SETTINGS =
            "org.rockbox.y2.ROUTE_SHIELD_BEGIN_SETTINGS";
    public static final String ACTION_BEGIN_STOCK =
            "org.rockbox.y2.ROUTE_SHIELD_BEGIN_STOCK";
    public static final String ACTION_USB_CONNECTED =
            "org.rockbox.y2.ROUTE_SHIELD_USB_CONNECTED";
    public static final String ACTION_USB_RETURN_BEGIN =
            "org.rockbox.y2.ROUTE_SHIELD_USB_RETURN_BEGIN";
    public static final String ACTION_USB_DISCONNECT_RECOVERY =
            "org.rockbox.y2.ROUTE_SHIELD_USB_DISCONNECT_RECOVERY";
    public static final String ACTION_STORAGE_CHANGED =
            "org.rockbox.y2.ROUTE_SHIELD_STORAGE_CHANGED";
    public static final String ACTION_NATIVE_EXIT_RECOVERY =
            "org.rockbox.y2.ROUTE_SHIELD_NATIVE_EXIT_RECOVERY";
    public static final String ACTION_FRAME_READY =
            "org.rockbox.y2.ROUTE_SHIELD_FRAME_READY";
    public static final String ACTION_ROOT_READY =
            "org.rockbox.y2.ROUTE_SHIELD_ROOT_READY";
    public static final String ACTION_ACTIVITY_READY =
            "org.rockbox.y2.ROUTE_SHIELD_ACTIVITY_READY";
    public static final String ACTION_SETTINGS_READY =
            "org.rockbox.y2.ROUTE_SHIELD_SETTINGS_READY";
    public static final String EXTRA_AUTHENTICATED_ROUTE =
            "org.rockbox.y2.extra.AUTHENTICATED_ROUTE";
    public static final String EXTRA_AUTHENTICATED_BOOT_ID =
            "org.rockbox.y2.extra.AUTHENTICATED_BOOT_ID";

    private static final long POLL_MS = 100L;
    private static final long STORAGE_QUIET_MS = 300L;
    private static final long FRAME_READY_TIMEOUT_MS = 30000L;
    private static final long SHIELD_HIDE_DELAY_MS = 120L;
    private static final long BOOT_NATIVE_RELEASE_GRACE_MS = 1500L;
    private static final long BOOT_WAKE_LOCK_TIMEOUT_MS = 45000L;
    private static final long USB_ROOT_READY_FAIL_OPEN_MS = 3000L;
    private static final long USB_STOCK_CLEANUP_FAIL_OPEN_MS = 6000L;
    private static final long STOCK_READY_STABLE_MS = 200L;
    private static final long STOCK_FAIL_OPEN_MS = 10000L;
    private static final long BOOT_FRAME_MS = 50L;
    /* P14 packages retain one exact 39-frame cycle.  Keep the optional Android
     * continuation loader aligned with the installed archive. */
    private static final int BOOT_FRAME_COUNT = 39;
    private static final long SYSTEM_ANIMATION_FIRST_FRAME_MS = 5967L;
    private static final long NATIVE_EXIT_WINDOW_MS = 60000L;
    private static final int MAX_NATIVE_EXIT_RECOVERIES = 3;
    private static final int Y2_FULLSCREEN_UI_FLAGS =
            View.SYSTEM_UI_FLAG_LOW_PROFILE
            | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION;

    private static final int MODE_IDLE = 0;
    private static final int MODE_BOOT = 1;
    private static final int MODE_USB_RETURN = 2;
    private static final int MODE_NATIVE_EXIT = 3;
    private static final int MODE_SETTINGS = 4;
    private static final int MODE_STOCK = 5;

    private static long nativeExitWindowStartMs;
    private static int nativeExitRecoveries;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private WindowManager windowManager;
    private PowerManager.WakeLock bootPresentationWakeLock;
    private View shield;
    private int mode = MODE_IDLE;
    private boolean launchRequested;
    private boolean frameTimeoutLogged;
    private long lastStorageChangeMs;
    private long launchRequestedMs;
    private long stockForegroundSinceMs;
    private ImageView bootAnimationView;
    private final ArrayList<Bitmap> bootFrames = new ArrayList<Bitmap>();
    private boolean bootFramesLoading;
    private int bootFrameIndex;
    private String pendingBootShieldReason;
    private volatile boolean serviceDestroyed;
    private boolean usbReturnFrameReady;
    private boolean usbReturnRootReady;
    private boolean usbStockCleanupStarted;
    private boolean usbStockCleanupComplete;
    private boolean usbReturnFinishScheduled;
    private int usbReturnGeneration;

    private final Runnable coordinator = new Runnable() {
        @Override
        public void run() {
            coordinate();
        }
    };

    private final Runnable bootAnimator = new Runnable() {
        @Override
        public void run() {
            if (shield == null || bootAnimationView == null
                    || bootFrames.isEmpty())
                return;
            bootAnimationView.setImageBitmap(
                    bootFrames.get(bootFrameIndex % bootFrames.size()));
            bootFrameIndex = (bootFrameIndex + 1) % bootFrames.size();
            handler.postDelayed(this, BOOT_FRAME_MS);
        }
    };

    @Override
    public void onCreate() {
        super.onCreate();
        serviceDestroyed = false;
        Y2Marker.installUncaughtExceptionHandler();
        windowManager = (WindowManager) getSystemService(Context.WINDOW_SERVICE);
        Y2Marker.write(this, "Y2RouteShieldService:onCreate process=route");
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent == null ? "" : intent.getAction();
        Y2Marker.write(this, "Y2RouteShieldService:onStartCommand action=" + action
                + " mode=" + mode + " launchRequested=" + launchRequested);

        String requiredRoute = (ACTION_BEGIN_SETTINGS.equals(action)
                || ACTION_SETTINGS_READY.equals(action))
                ? Y2BootState.BOOT_SETTINGS
                : (ACTION_BEGIN_STOCK.equals(action)
                        ? Y2BootState.BOOT_STOCK : Y2BootState.BOOT_ROCKBOX);
        if (!acceptAuthenticatedRouteStart(intent, action, requiredRoute)) {
            Y2Marker.write(this,
                    "Y2RouteShieldService:reject route start"
                    + " action=" + action
                    + " requiredRoute=" + requiredRoute
                    + " currentRoute="
                    + Y2BootState.getCurrentFirmwareRoute(this)
                    + " intentRoute=" + authenticatedRoute(intent)
                    + " intentBootId=" + authenticatedBootId(intent)
                    + " currentBootId=" + Y2BootState.currentBootId());
            hideShield("effective-route-mismatch");
            stopSelf();
            return START_NOT_STICKY;
        }

        if (ACTION_BEGIN_BOOT.equals(action)) {
            mode = MODE_BOOT;
            launchRequested = false;
            frameTimeoutLogged = false;
            acquireBootPresentationWakeLock("rockbox");
            Y2Marker.write(this,
                    "Y2RouteShieldService:native bootanimation owns cold-boot surface");
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_BEGIN_SETTINGS.equals(action)) {
            mode = MODE_SETTINGS;
            launchRequested = false;
            frameTimeoutLogged = false;
            acquireBootPresentationWakeLock("settings");
            Y2Marker.write(this,
                    "Y2RouteShieldService:native bootanimation owns settings surface");
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_BEGIN_STOCK.equals(action)) {
            mode = MODE_STOCK;
            launchRequested = false;
            frameTimeoutLogged = false;
            stockForegroundSinceMs = 0L;
            acquireBootPresentationWakeLock("stock");
            Y2Marker.write(this,
                    "Y2RouteShieldService:native bootanimation owns stock surface");
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_USB_CONNECTED.equals(action)) {
            handler.removeCallbacks(coordinator);
            mode = MODE_IDLE;
            launchRequested = false;
            frameTimeoutLogged = false;
            hideShield("usb-systemui-owner");
            stopSelf();
            return START_NOT_STICKY;
        }

        if (ACTION_USB_RETURN_BEGIN.equals(action)) {
            if (!Y2BootState.isUsbReturnPending(this)) {
                Y2Marker.write(this,
                        "Y2RouteShieldService:ignore unarmed USB return begin");
                hideShield("unarmed-usb-return");
                mode = MODE_IDLE;
                launchRequested = false;
                frameTimeoutLogged = false;
                stopSelf();
                return START_NOT_STICKY;
            }
            mode = MODE_USB_RETURN;
            launchRequested = false;
            frameTimeoutLogged = false;
            beginUsbReturnPresentation();
            lastStorageChangeMs = SystemClock.elapsedRealtime();
            showShield("usb-return-begin");
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_USB_DISCONNECT_RECOVERY.equals(action)) {
            mode = MODE_USB_RETURN;
            launchRequested = false;
            frameTimeoutLogged = false;
            beginUsbReturnPresentation();
            lastStorageChangeMs = SystemClock.elapsedRealtime();
            showShield("usb-disconnect-recovery");
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_STORAGE_CHANGED.equals(action)) {
            boolean ownedUsbReturn = mode == MODE_USB_RETURN
                    && (launchRequested || shield != null);
            if (!ownedUsbReturn && !Y2BootState.isUsbReturnPending(this)) {
                Y2Marker.write(this,
                        "Y2RouteShieldService:ignore storage change without USB return");
                hideShield("storage-change-without-return");
                mode = MODE_IDLE;
                launchRequested = false;
                frameTimeoutLogged = false;
                stopSelf();
                return START_NOT_STICKY;
            }
            if (ownedUsbReturn) {
                Y2Marker.write(this,
                        "Y2RouteShieldService:retain owned USB return across"
                        + " stale preference state"
                        + " launchRequested=" + launchRequested);
            }
            mode = MODE_USB_RETURN;
            lastStorageChangeMs = SystemClock.elapsedRealtime();
            showShield("storage-changed");
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_NATIVE_EXIT_RECOVERY.equals(action)) {
            long now = SystemClock.elapsedRealtime();
            if (nativeExitWindowStartMs == 0L
                    || now - nativeExitWindowStartMs > NATIVE_EXIT_WINDOW_MS) {
                nativeExitWindowStartMs = now;
                nativeExitRecoveries = 0;
            }
            nativeExitRecoveries++;
            if (nativeExitRecoveries > MAX_NATIVE_EXIT_RECOVERIES) {
                Y2Marker.write(this,
                        "Y2RouteShieldService:native-exit recovery budget exhausted"
                        + " count=" + nativeExitRecoveries
                        + " windowStartMs=" + nativeExitWindowStartMs);
                hideShield("native-exit-budget-exhausted");
                mode = MODE_IDLE;
                launchRequested = false;
                frameTimeoutLogged = false;
                stopSelf();
                return START_NOT_STICKY;
            }
            mode = MODE_NATIVE_EXIT;
            launchRequested = false;
            frameTimeoutLogged = false;
            lastStorageChangeMs = now;
            showShield("native-exit-recovery");
            Y2Marker.write(this,
                    "Y2RouteShieldService:native-exit recovery armed"
                    + " count=" + nativeExitRecoveries);
            scheduleNow();
            return START_STICKY;
        }

        if (ACTION_FRAME_READY.equals(action)) {
            if (launchRequested) {
                if (mode == MODE_BOOT) {
                    Y2Marker.write(this,
                            "Y2RouteShieldService:first native frame retained"
                            + " until Rockbox root menu is drawn");
                    return START_STICKY;
                }
                if (mode == MODE_USB_RETURN) {
                    Y2BootState.completeUsbStorageReturn(
                            this, "route-shield-rockbox-frame-ready");
                    usbReturnFrameReady = true;
                    startUsbStockCleanup();
                    final int generation = usbReturnGeneration;
                    handler.postDelayed(new Runnable() {
                        @Override
                        public void run() {
                            if (generation != usbReturnGeneration
                                    || mode != MODE_USB_RETURN
                                    || usbReturnRootReady)
                                return;
                            usbReturnRootReady = true;
                            Y2Marker.write(Y2RouteShieldService.this,
                                    "Y2RouteShieldService:USB root readiness"
                                    + " timed out; using bounded fail-open");
                            maybeFinishUsbReturnPresentation();
                        }
                    }, USB_ROOT_READY_FAIL_OPEN_MS);
                    maybeFinishUsbReturnPresentation();
                    return START_STICKY;
                }
                if (mode == MODE_NATIVE_EXIT) {
                    Y2BootState.completeUsbStorageReturn(
                            this, "route-shield-rockbox-frame-ready");
                }
                handler.removeCallbacks(coordinator);
                handler.postDelayed(new Runnable() {
                    @Override
                    public void run() {
                        hideShield("rockbox-first-frame");
                        mode = MODE_IDLE;
                        launchRequested = false;
                        frameTimeoutLogged = false;
                        stopSelf();
                    }
                }, SHIELD_HIDE_DELAY_MS);
            } else {
                Y2Marker.write(this,
                        "Y2RouteShieldService:ignore frame without owned launch");
                hideShield("frame-without-owned-launch");
                mode = MODE_IDLE;
                frameTimeoutLogged = false;
                stopSelf();
            }
            return START_STICKY;
        }

        if (ACTION_ROOT_READY.equals(action)) {
            if (launchRequested && mode == MODE_BOOT) {
                handler.removeCallbacks(coordinator);
                handler.postDelayed(new Runnable() {
                    @Override
                    public void run() {
                        hideShield("rockbox-root-menu-ready");
                        mode = MODE_IDLE;
                        launchRequested = false;
                        frameTimeoutLogged = false;
                        stopSelf();
                    }
                }, BOOT_NATIVE_RELEASE_GRACE_MS);
            } else if (launchRequested && mode == MODE_USB_RETURN) {
                usbReturnRootReady = true;
                Y2Marker.write(this,
                        "Y2RouteShieldService:USB root menu ready;"
                        + " awaiting hidden Stock cleanup");
                maybeFinishUsbReturnPresentation();
            } else {
                Y2Marker.write(this,
                        "Y2RouteShieldService:ignore root readiness"
                        + " mode=" + mode
                        + " launchRequested=" + launchRequested);
            }
            return START_STICKY;
        }

        if (ACTION_ACTIVITY_READY.equals(action)) {
            if (launchRequested
                    && (mode == MODE_USB_RETURN || mode == MODE_NATIVE_EXIT)) {
                Y2BootState.completeUsbStorageReturn(
                        this, "route-shield-existing-activity-ready");
                handler.removeCallbacks(coordinator);
                handler.postDelayed(new Runnable() {
                    @Override
                    public void run() {
                        hideShield("rockbox-existing-activity-ready");
                        mode = MODE_IDLE;
                        launchRequested = false;
                        frameTimeoutLogged = false;
                        stopSelf();
                    }
                }, SHIELD_HIDE_DELAY_MS);
            } else {
                Y2Marker.write(this,
                        "Y2RouteShieldService:ignore existing activity readiness"
                        + " mode=" + mode
                        + " launchRequested=" + launchRequested);
                stopSelf();
            }
            return START_NOT_STICKY;
        }

        if (ACTION_SETTINGS_READY.equals(action)) {
            if (launchRequested && mode == MODE_SETTINGS) {
                handler.removeCallbacks(coordinator);
                handler.postDelayed(new Runnable() {
                    @Override
                    public void run() {
                        hideShield("settings-first-window");
                        mode = MODE_IDLE;
                        launchRequested = false;
                        frameTimeoutLogged = false;
                        stopSelf();
                    }
                }, SHIELD_HIDE_DELAY_MS);
            } else {
                Y2Marker.write(this,
                        "Y2RouteShieldService:ignore settings readiness"
                        + " mode=" + mode
                        + " launchRequested=" + launchRequested);
                stopSelf();
            }
            return START_NOT_STICKY;
        }

        return START_STICKY;
    }

    /**
     * BEGIN_* is sent only by authenticated in-package route owners.  Copying
     * their boot-bound decision into this process closes Android 4.4's
     * MODE_MULTI_PROCESS reload race: the route process can receive a storage
     * broadcast and cache `unset` a few milliseconds before Firmware Home
     * commits the real route.  Readiness callbacks still require the normal
     * current-session state and cannot establish a route themselves.
     */
    private boolean acceptAuthenticatedRouteStart(Intent intent, String action,
            String requiredRoute) {
        if (Y2BootState.isCurrentFirmwareRoute(this, requiredRoute))
            return true;

        boolean beginAction = ACTION_BEGIN_BOOT.equals(action)
                || ACTION_BEGIN_SETTINGS.equals(action)
                || ACTION_BEGIN_STOCK.equals(action);
        String route = authenticatedRoute(intent);
        String bootId = authenticatedBootId(intent);
        String currentBootId = Y2BootState.currentBootId();
        if (!beginAction || !requiredRoute.equals(route)
                || currentBootId.length() == 0
                || !currentBootId.equals(bootId))
            return false;

        Y2BootState.beginFirmwareRouteSession(this, route,
                "route-shield-authenticated-intent");
        boolean accepted = Y2BootState.isCurrentFirmwareRoute(
                this, requiredRoute);
        Y2Marker.write(this,
                "Y2RouteShieldService:authenticated route handoff"
                + " action=" + action
                + " route=" + route
                + " bootId=" + bootId
                + " accepted=" + accepted
                + " transport=explicit-in-package-intent");
        return accepted;
    }

    private static String authenticatedRoute(Intent intent) {
        String value = intent == null ? null : intent.getStringExtra(
                EXTRA_AUTHENTICATED_ROUTE);
        return value == null ? "" : value;
    }

    private static String authenticatedBootId(Intent intent) {
        String value = intent == null ? null : intent.getStringExtra(
                EXTRA_AUTHENTICATED_BOOT_ID);
        return value == null ? "" : value;
    }

    private void beginUsbReturnPresentation() {
        usbReturnGeneration++;
        usbReturnFrameReady = false;
        usbReturnRootReady = false;
        usbStockCleanupStarted = false;
        usbStockCleanupComplete = false;
        usbReturnFinishScheduled = false;
    }

    private void startUsbStockCleanup() {
        if (usbStockCleanupStarted)
            return;
        usbStockCleanupStarted = true;
        final int generation = usbReturnGeneration;
        Y2Marker.write(this,
                "Y2RouteShieldService:hidden Stock cleanup started"
                + " before USB shield release");
        Y2SystemControl.clearHiddenStockAfterRockboxUsbReturn(
                this, "route-shield-usb-return", new Runnable() {
                    @Override
                    public void run() {
                        handler.post(new Runnable() {
                            @Override
                            public void run() {
                                if (generation != usbReturnGeneration
                                        || mode != MODE_USB_RETURN)
                                    return;
                                usbStockCleanupComplete = true;
                                Y2Marker.write(Y2RouteShieldService.this,
                                        "Y2RouteShieldService:hidden Stock"
                                        + " cleanup confirmed before USB"
                                        + " shield release");
                                maybeFinishUsbReturnPresentation();
                            }
                        });
                    }
                });
        handler.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (generation != usbReturnGeneration
                        || mode != MODE_USB_RETURN
                        || usbStockCleanupComplete)
                    return;
                usbStockCleanupComplete = true;
                Y2Marker.write(Y2RouteShieldService.this,
                        "Y2RouteShieldService:hidden Stock cleanup"
                        + " timed out; using bounded fail-open");
                maybeFinishUsbReturnPresentation();
            }
        }, USB_STOCK_CLEANUP_FAIL_OPEN_MS);
    }

    private void maybeFinishUsbReturnPresentation() {
        if (mode != MODE_USB_RETURN || usbReturnFinishScheduled
                || !usbReturnFrameReady || !usbReturnRootReady
                || !usbStockCleanupComplete)
            return;
        usbReturnFinishScheduled = true;
        handler.removeCallbacks(coordinator);
        handler.postDelayed(new Runnable() {
            @Override
            public void run() {
                if (mode != MODE_USB_RETURN)
                    return;
                hideShield("rockbox-root-and-stock-clean");
                mode = MODE_IDLE;
                launchRequested = false;
                frameTimeoutLogged = false;
                stopSelf();
            }
        }, SHIELD_HIDE_DELAY_MS);
    }

    private void coordinate() {
        if (mode == MODE_IDLE)
            return;

        if (mode == MODE_STOCK) {
            long now = SystemClock.elapsedRealtime();
            if (!"1".equals(readProperty("sys.boot_completed"))) {
                handler.postDelayed(coordinator, POLL_MS);
                return;
            }
            if (!launchRequested) {
                launchRequested = true;
                launchRequestedMs = now;
                Y2Marker.write(this,
                        "Y2RouteShieldService:Stock handoff monitoring started");
            }
            if (isStockForeground()) {
                if (stockForegroundSinceMs == 0L)
                    stockForegroundSinceMs = now;
                if (now - stockForegroundSinceMs >= STOCK_READY_STABLE_MS) {
                    hideShield("stock-first-window");
                    mode = MODE_IDLE;
                    launchRequested = false;
                    stopSelf();
                    return;
                }
            } else {
                stockForegroundSinceMs = 0L;
            }
            if (now - launchRequestedMs >= STOCK_FAIL_OPEN_MS) {
                hideShield("stock-window-timeout-fail-open");
                mode = MODE_IDLE;
                launchRequested = false;
                stopSelf();
                return;
            }
            handler.postDelayed(coordinator, POLL_MS);
            return;
        }

        if (!launchRequested) {
            if (mode == MODE_BOOT && !storageReady(false)) {
                handler.postDelayed(coordinator, POLL_MS);
                return;
            }
            if ((mode == MODE_USB_RETURN || mode == MODE_NATIVE_EXIT)
                    && !storageReady(true)) {
                handler.postDelayed(coordinator, POLL_MS);
                return;
            }
            if (mode == MODE_SETTINGS) {
                launchBootSettings("authenticated-route");
                handler.postDelayed(coordinator, POLL_MS);
                return;
            }
            String reason = mode == MODE_BOOT ? "boot-storage-ready"
                    : (mode == MODE_USB_RETURN ? "usb-storage-ready"
                            : "native-exit-storage-ready");
            launchRockbox(reason);
            handler.postDelayed(coordinator, POLL_MS);
            return;
        }

        if (!frameTimeoutLogged
                && SystemClock.elapsedRealtime() - launchRequestedMs
                        >= FRAME_READY_TIMEOUT_MS) {
            frameTimeoutLogged = true;
            Y2Marker.write(this,
                    "Y2RouteShieldService:readiness still pending; preserving"
                    + " single animation owner mode=" + mode);
        }
        handler.postDelayed(coordinator, POLL_MS);
    }

    private boolean storageReady(boolean requireSecondaryAndQuiet) {
        File primary = Environment.getExternalStorageDirectory();
        boolean primaryReady = Environment.MEDIA_MOUNTED.equals(
                Environment.getExternalStorageState())
                && primary != null && primary.canRead() && primary.canWrite();
        /* Cold boot can begin native startup as soon as the primary volume is
         * usable. RockboxActivity retains its bounded storage verification;
         * the stricter secondary-volume/quiet gate remains exclusive to USB
         * return and native-exit recovery. */
        if (!requireSecondaryAndQuiet)
            return primaryReady;
        boolean secondaryExpected = Y2BootState.isSecondaryStorageExpected(this);
        boolean secondaryReady = !secondaryExpected
                || (new File("/storage/sdcard1").canRead()
                        && new File("/storage/sdcard1").canWrite());
        boolean quiet = SystemClock.elapsedRealtime() - lastStorageChangeMs
                >= STORAGE_QUIET_MS;
        return primaryReady && secondaryReady && quiet;
    }

    private void launchRockbox(String reason) {
        if (!Y2RockboxLaunchAuthorization.arm(
                this, "route-shield:" + reason)) {
            Y2Marker.write(this,
                    "Y2RouteShieldService:launch authorization failed"
                    + " reason=" + reason);
            hideShield("rockbox-authorization-failed");
            mode = MODE_IDLE;
            launchRequested = false;
            stopSelf();
            return;
        }
        launchRequested = true;
        launchRequestedMs = SystemClock.elapsedRealtime();
        Y2BootState.prepareRockboxLaunch(this, "route-shield-" + reason);
        Intent activity = new Intent(this, RockboxActivity.class);
        activity.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                | Intent.FLAG_ACTIVITY_CLEAR_TOP
                | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        startActivity(activity);
        Y2Marker.write(this,
                "Y2RouteShieldService:single-owner launch reason=" + reason);
    }

    private void launchBootSettings(String reason) {
        launchRequested = true;
        launchRequestedMs = SystemClock.elapsedRealtime();
        Intent activity = new Intent(this, Y2BootSettingsActivity.class);
        activity.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                | Intent.FLAG_ACTIVITY_CLEAR_TOP
                | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        startActivity(activity);
        Y2Marker.write(this,
                "Y2RouteShieldService:Boot Settings launch reason=" + reason);
    }

    private void showShield(String reason) {
        if (shield != null)
            return;
        try {
            if ("boot".equals(reason) || "settings".equals(reason)
                    || "stock".equals(reason)) {
                pendingBootShieldReason = reason;
                loadBootFrames();
                return;
            } else {
                TextView message = new TextView(this);
                message.setBackgroundColor(Color.rgb(4, 3, 28));
                message.setTextColor(Color.WHITE);
                message.setTextSize(28.0f);
                message.setGravity(Gravity.CENTER);
                if (reason.indexOf("usb") >= 0
                    || reason.indexOf("native-exit") >= 0
                    || reason.indexOf("storage") >= 0) {
                    message.setText("Rockbox\nRestoring storage...");
                } else {
                    message.setText("Rockbox\nStarting...");
                }
                shield = message;
            }
            addShieldWindow(reason);
        } catch (Throwable t) {
            shield = null;
            Y2Marker.write(this,
                    "Y2RouteShieldService:shield show failed reason=" + reason, t);
        }
    }

    private void showPreparedBootShield(String reason) {
        if (shield != null || bootFrames.isEmpty()
                || reason == null || serviceDestroyed)
            return;
        try {
            ImageView animation = new ImageView(this);
            animation.setBackgroundColor(Color.BLACK);
            animation.setScaleType(ImageView.ScaleType.FIT_CENTER);
            long elapsed = SystemClock.elapsedRealtime();
            long animationElapsed = Math.max(
                    0L, elapsed - SYSTEM_ANIMATION_FIRST_FRAME_MS);
            bootFrameIndex = (int) ((animationElapsed / BOOT_FRAME_MS)
                    % bootFrames.size());
            animation.setImageBitmap(bootFrames.get(bootFrameIndex));
            bootFrameIndex = (bootFrameIndex + 1) % bootFrames.size();
            bootAnimationView = animation;
            shield = animation;
            addShieldWindow(reason);
            handler.removeCallbacks(bootAnimator);
            handler.postDelayed(bootAnimator, BOOT_FRAME_MS);
        } catch (Throwable t) {
            bootAnimationView = null;
            shield = null;
            Y2Marker.write(this,
                    "Y2RouteShieldService:prepared boot shield failed reason="
                    + reason, t);
        }
    }

    private void addShieldWindow(String reason) {
        try {
            WindowManager.LayoutParams params = new WindowManager.LayoutParams(
                    WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.TYPE_SYSTEM_ALERT,
                    WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                            | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                            | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                            | WindowManager.LayoutParams.FLAG_FULLSCREEN
                            | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON,
                    PixelFormat.OPAQUE);
            params.gravity = Gravity.LEFT | Gravity.TOP;
            params.screenBrightness = 1.0f;
            params.systemUiVisibility = Y2_FULLSCREEN_UI_FLAGS;
            params.setTitle("Y2 Rockbox route shield");
            windowManager.addView(shield, params);
            Y2Marker.write(this,
                    "Y2RouteShieldService:shield shown reason=" + reason);
        } catch (Throwable t) {
            shield = null;
            Y2Marker.write(this,
                    "Y2RouteShieldService:shield show failed reason=" + reason, t);
        }
    }

    private void hideShield(String reason) {
        pendingBootShieldReason = null;
        releaseBootPresentationWakeLock(reason);
        if (shield == null)
            return;
        try {
            windowManager.removeViewImmediate(shield);
            Y2Marker.write(this,
                    "Y2RouteShieldService:shield hidden reason=" + reason);
        } catch (Throwable t) {
            Y2Marker.write(this,
                    "Y2RouteShieldService:shield hide failed reason=" + reason, t);
        } finally {
            handler.removeCallbacks(bootAnimator);
            bootAnimationView = null;
            shield = null;
        }
    }

    private void loadBootFrames() {
        if (!bootFrames.isEmpty()) {
            showPreparedBootShield(pendingBootShieldReason);
            return;
        }
        if (bootFramesLoading)
            return;
        bootFramesLoading = true;
        new Thread(new Runnable() {
            @Override
            public void run() {
                final ArrayList<Bitmap> decoded = new ArrayList<Bitmap>();
                ZipFile archive = null;
                try {
                    archive = new ZipFile("/system/media/bootanimation.zip");
                    BitmapFactory.Options options = new BitmapFactory.Options();
                    options.inPreferredConfig = Bitmap.Config.RGB_565;
                    options.inDither = false;
                    for (int index = 0; index < BOOT_FRAME_COUNT; index++) {
                        String name = String.format(
                                "part0/SPYCE_%05d.jpg", index);
                        ZipEntry entry = archive.getEntry(name);
                        if (entry == null)
                            break;
                        InputStream input = archive.getInputStream(entry);
                        Bitmap frame;
                        try {
                            frame = BitmapFactory.decodeStream(
                                    input, null, options);
                        } finally {
                            input.close();
                        }
                        if (frame == null)
                            throw new IllegalStateException(
                                    "Could not decode " + name);
                        decoded.add(frame);
                    }
                    if (decoded.size() != BOOT_FRAME_COUNT)
                        throw new IllegalStateException(
                                "Expected " + BOOT_FRAME_COUNT
                                + " boot frames, got " + decoded.size());
                    handler.post(new Runnable() {
                        @Override
                        public void run() {
                            if (serviceDestroyed) {
                                for (Bitmap frame : decoded)
                                    frame.recycle();
                                return;
                            }
                            bootFrames.clear();
                            bootFrames.addAll(decoded);
                            bootFramesLoading = false;
                            Y2Marker.write(Y2RouteShieldService.this,
                                    "Y2RouteShieldService:boot continuation ready"
                                    + " frames=" + bootFrames.size());
                            showPreparedBootShield(pendingBootShieldReason);
                        }
                    });
                } catch (final Throwable t) {
                    for (Bitmap frame : decoded)
                        frame.recycle();
                    handler.post(new Runnable() {
                        @Override
                        public void run() {
                            if (serviceDestroyed)
                                return;
                            bootFramesLoading = false;
                            Y2Marker.write(Y2RouteShieldService.this,
                                    "Y2RouteShieldService:boot continuation failed", t);
                        }
                    });
                } finally {
                    if (archive != null) {
                        try {
                            archive.close();
                        } catch (Throwable ignored) {
                        }
                    }
                }
            }
        }, "y2-boot-continuation-loader").start();
    }

    private boolean isStockForeground() {
        try {
            ActivityManager manager = (ActivityManager)
                    getSystemService(Context.ACTIVITY_SERVICE);
            List<ActivityManager.RunningTaskInfo> tasks =
                    manager.getRunningTasks(1);
            if (tasks == null || tasks.isEmpty())
                return false;
            ComponentName top = tasks.get(0).topActivity;
            return top != null && "com.innioasis.y2".equals(
                    top.getPackageName());
        } catch (Throwable t) {
            Y2Marker.write(this,
                    "Y2RouteShieldService:Stock foreground check failed", t);
            return false;
        }
    }

    private void scheduleNow() {
        handler.removeCallbacks(coordinator);
        handler.post(coordinator);
    }

    private void acquireBootPresentationWakeLock(String route) {
        if (bootPresentationWakeLock != null
                && bootPresentationWakeLock.isHeld())
            return;
        try {
            PowerManager powerManager = (PowerManager)
                    getSystemService(Context.POWER_SERVICE);
            if (powerManager == null)
                throw new IllegalStateException("PowerManager unavailable");
            bootPresentationWakeLock = powerManager.newWakeLock(
                    PowerManager.PARTIAL_WAKE_LOCK,
                    "Y2:boot-presentation");
            bootPresentationWakeLock.setReferenceCounted(false);
            bootPresentationWakeLock.acquire(BOOT_WAKE_LOCK_TIMEOUT_MS);
            Y2Marker.write(this,
                    "Y2RouteShieldService:boot presentation wake lock acquired"
                    + " route=" + route
                    + " timeoutMs=" + BOOT_WAKE_LOCK_TIMEOUT_MS
                    + " brightnessOwner=native-animation"
                    + " brightnessOverride=none");
        } catch (Throwable t) {
            bootPresentationWakeLock = null;
            Y2Marker.write(this,
                    "Y2RouteShieldService:boot presentation wake lock failed"
                    + " route=" + route, t);
        }
    }

    private void releaseBootPresentationWakeLock(String reason) {
        if (bootPresentationWakeLock == null)
            return;
        try {
            if (bootPresentationWakeLock.isHeld())
                bootPresentationWakeLock.release();
            Y2Marker.write(this,
                    "Y2RouteShieldService:boot presentation wake lock released"
                    + " reason=" + reason);
        } catch (Throwable t) {
            Y2Marker.write(this,
                    "Y2RouteShieldService:boot presentation wake lock release failed"
                    + " reason=" + reason, t);
        } finally {
            bootPresentationWakeLock = null;
        }
    }

    private static String readProperty(String name) {
        Process process = null;
        BufferedReader reader = null;
        try {
            process = Runtime.getRuntime().exec(new String[] {"getprop", name});
            reader = new BufferedReader(new InputStreamReader(process.getInputStream()));
            String value = reader.readLine();
            process.waitFor();
            return value == null ? "" : value.trim();
        } catch (Throwable ignored) {
            return "";
        } finally {
            if (reader != null) {
                try {
                    reader.close();
                } catch (Throwable ignored) {
                }
            }
            if (process != null)
                process.destroy();
        }
    }

    @Override
    public void onDestroy() {
        serviceDestroyed = true;
        handler.removeCallbacksAndMessages(null);
        hideShield("service-destroy");
        releaseBootPresentationWakeLock("service-destroy-finally");
        for (Bitmap frame : bootFrames)
            frame.recycle();
        bootFrames.clear();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
