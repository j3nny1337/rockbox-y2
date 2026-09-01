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


import android.app.Activity;
import android.app.ProgressDialog;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.ResultReceiver;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Toast;
import android.os.Environment;
import java.io.File;

public class RockboxActivity extends Activity 
{
    private static final long USB_RETURN_SETTLE_MS = 0L;
    private static final int Y2_FULLSCREEN_UI_FLAGS =
            View.SYSTEM_UI_FLAG_LOW_PROFILE
            | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION;
    private boolean framebufferAttached;
    private boolean fullscreenLifecycleActive;
    private final Handler fullscreenHandler = new Handler();
    private final Runnable fullscreenReassert = new Runnable() {
        @Override
        public void run() {
            if (!fullscreenLifecycleActive || isFinishing())
                return;
            applyFullscreenUi("settle-pass");
        }
    };

    /** Called when the activity is first created. */
    @Override
    public void onCreate(Bundle savedInstanceState) 
    {
        Y2Marker.installUncaughtExceptionHandler();
        Y2RockboxLaunchAuthorization.adopt(
                this, "RockboxActivity:onCreate");
        if (!Y2BootState.canLaunchRockbox(this, "RockboxActivity:onCreate")) {
            Y2Marker.write(this, "RockboxActivity:finish denied by launch guard "
                    + Y2BootState.describe(this));
            super.onCreate(savedInstanceState);
            finish();
            return;
        }
        if (!Y2BootState.beginRockboxProcessLaunch(this, "RockboxActivity:onCreate")) {
            Y2Marker.write(this, "RockboxActivity:finish blocked by rapid relaunch guard "
                    + Y2BootState.describe(this));
            super.onCreate(savedInstanceState);
            finish();
            return;
        }
        Y2Marker.write(this, "RockboxActivity:onCreate start "
                + Y2BootState.describe(this));
        super.onCreate(savedInstanceState);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().setBackgroundDrawable(new ColorDrawable(Color.BLACK));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SHOW_WHEN_LOCKED
                | WindowManager.LayoutParams.FLAG_TURN_SCREEN_ON);
        applyFullscreenUi("onCreate");
        waitForStorageAndInit(0);
        Y2Marker.write(this, "RockboxActivity:onCreate end");
    }

    private void waitForStorageAndInit(final int attempt) {
        final int MAX_ATTEMPTS = 20;
        final String state = Environment.getExternalStorageState();
        File storageDir = Environment.getExternalStorageDirectory();
        Y2Marker.write(this, "RockboxActivity:checkExternalStorage attempt=" + attempt
                + " state=" + state
                + " path=" + storageDir.getAbsolutePath()
                + " exists=" + storageDir.exists()
                + " isDirectory=" + storageDir.isDirectory()
                + " canRead=" + storageDir.canRead()
                + " canWrite=" + storageDir.canWrite());
        boolean primaryReady = Environment.MEDIA_MOUNTED.equals(state)
                && storageDir.exists()
                && storageDir.isDirectory()
                && storageDir.canRead()
                && storageDir.canWrite();
        boolean pendingUsbReturn = Y2BootState.isUsbReturnPending(this);
        boolean persistedReturnCandidate =
                Y2BootState.isLatestStorageEventReturnCandidate(this);
        boolean secondaryReady = !Y2BootState.isSecondaryStorageExpected(this)
                || new File("/storage/sdcard1").canRead()
                || attempt >= 15;
        /*
         * The storage receiver runs in :route while this activity runs in the
         * main process. Android 4.4's MODE_MULTI_PROCESS cache can retain the
         * preceding MEDIA_UNMOUNTED value even after :route has committed
         * MEDIA_MOUNTED. Live, readable mounted volumes are the authoritative
         * return gate: unlike the preference, they cannot be true while mass
         * storage still owns the media.
         */
        boolean verifiedMountedReturn = pendingUsbReturn
                && primaryReady && secondaryReady;
        boolean quietReturn = !pendingUsbReturn
                || verifiedMountedReturn
                || (persistedReturnCandidate
                && Y2BootState.storageEventAgeMs(this) >= USB_RETURN_SETTLE_MS);
        Y2Marker.write(this, "RockboxActivity:storageGate"
                + " pendingUsbReturn=" + pendingUsbReturn
                + " persistedReturnCandidate=" + persistedReturnCandidate
                + " verifiedMountedReturn=" + verifiedMountedReturn
                + " quietReturn=" + quietReturn
                + " storageEventAgeMs=" + Y2BootState.storageEventAgeMs(this)
                + " secondaryExpected=" + Y2BootState.isSecondaryStorageExpected(this)
                + " secondaryReady=" + secondaryReady);
        if (primaryReady && quietReturn && secondaryReady) {
            if (pendingUsbReturn) {
                if (verifiedMountedReturn && !persistedReturnCandidate) {
                    Y2Marker.write(this,
                            "RockboxActivity:live mounted storage overrides"
                            + " stale cross-process return event");
                }
                if (Y2RockboxLaunchAuthorization
                        .isCurrentProcessAuthorized()) {
                    Y2Marker.write(this,
                            "RockboxActivity:route process owns USB return"
                            + " completion after first framebuffer");
                } else {
                    Y2BootState.completeUsbStorageReturn(
                            this, "activity-storage-gate");
                }
            }
            startRockboxService();
        } else if (attempt < MAX_ATTEMPTS - 1) {
            new Handler().postDelayed(new Runnable() {
                @Override
                public void run() {
                    waitForStorageAndInit(attempt + 1);
                }
            }, 1000);
        } else {
            Toast.makeText(this, "Storage is not ready for Rockbox.", Toast.LENGTH_LONG).show();
            Y2Marker.write(this, "RockboxActivity:storage unavailable, not starting service");
            finish();
        }
    }

    private void startRockboxService() {
        Y2Marker.write(this, "RockboxActivity:startRockboxService");
        Intent intent = new Intent(this, RockboxService.class);
        intent.setAction(Intent.ACTION_MAIN);
        intent.putExtra("callback", new ResultReceiver(new Handler(getMainLooper())) {
            private boolean unzip = false;
            private ProgressDialog loadingdialog;
            private void createProgressDialog()
            {
                loadingdialog = new ProgressDialog(RockboxActivity.this);
                loadingdialog.setMessage(getString(R.string.rockbox_extracting));
                loadingdialog.setProgressStyle(ProgressDialog.STYLE_HORIZONTAL);
                loadingdialog.setIndeterminate(true);
                loadingdialog.setCancelable(false);
                loadingdialog.show();
            }

            @Override
            protected void onReceiveResult(final int resultCode, final Bundle resultData)
            {
                if (resultCode != RockboxService.RESULT_LIB_LOAD_PROGRESS) {
                    Y2Marker.write(RockboxActivity.this,
                            "RockboxActivity:onReceiveResult resultCode=" + resultCode);
                }
                switch (resultCode) {
                    case RockboxService.RESULT_INVOKING_MAIN:
                        if (loadingdialog != null)
                            loadingdialog.dismiss();
                        attachFramebufferIfNeeded(
                                "before native main display");
                        break;
                    case RockboxService.RESULT_LIB_LOAD_PROGRESS:
                        if (loadingdialog == null)
                            createProgressDialog();
                        loadingdialog.setIndeterminate(false);
                        loadingdialog.setMax(resultData.getInt("max", 100));
                        loadingdialog.setProgress(resultData.getInt("value", 0));
                        int max = resultData.getInt("max", 100);
                        int value = resultData.getInt("value", 0);
                        if (value == 1 || value == max || value % 100 == 0) {
                            Y2Marker.write(RockboxActivity.this,
                                    "RockboxActivity:extract progress value=" + value
                                    + " max=" + max);
                        }
                        break;
                    case RockboxService.RESULT_LIB_LOADED:
                        unzip = resultData.getBoolean("unzip");
                        break;
                    case RockboxService.RESULT_SERVICE_RUNNING:
                        if (!unzip) /* defer to RESULT_INVOKING_MAIN */
                        {
                            attachFramebufferIfNeeded("for running service");
                        }
                        setServiceActivity(true);
                        break;
                    case RockboxService.RESULT_ERROR_OCCURED:
                        Toast.makeText(RockboxActivity.this, resultData.getString("error"), Toast.LENGTH_LONG);
                        break;
                    case RockboxService.RESULT_ROCKBOX_EXIT:
                        finish();
                        break;
                }
            }
        });
        startService(intent);
        Y2Marker.write(this, "RockboxActivity:startService returned");
    }

    private void attachFramebufferIfNeeded(String reason)
    {
        if (framebufferAttached) {
            Y2Marker.write(this,
                    "RockboxActivity:framebuffer attach skipped already attached "
                    + "reason=" + reason);
            return;
        }
        Y2Marker.write(this,
                "RockboxActivity:creating framebuffer " + reason);
        RockboxFramebuffer framebuffer = new RockboxFramebuffer(this);
        setContentView(framebuffer);
        framebuffer.requestFocus();
        framebufferAttached = true;
        applyFullscreenUi("framebuffer-attached");
        scheduleFullscreenReasserts("framebuffer-attached");
        Y2Marker.write(this,
                "RockboxActivity:framebuffer attached " + reason);
    }

    private void setServiceActivity(boolean set)
    {
        RockboxService s = RockboxService.getInstance();
        if (s != null)
            s.setActivity(set ? this : null);
    }

    @Override
    protected void onNewIntent(Intent intent)
    {
        super.onNewIntent(intent);
        setIntent(intent);
        if (Y2BootState.isUsbReturnPending(this)
                && Y2BootState.isLatestStorageEventReturnCandidate(this)
                && Y2BootState.storageEventAgeMs(this) >= USB_RETURN_SETTLE_MS) {
            if (!Y2RockboxLaunchAuthorization.isCurrentProcessAuthorized()) {
                Y2BootState.completeUsbStorageReturn(this,
                        "existing-activity-stable-storage-reassert");
            }
        }
        applyFullscreenUi("onNewIntent");
        scheduleFullscreenReasserts("onNewIntent");
        Y2Marker.write(this, "RockboxActivity:onNewIntent "
                + Y2BootState.describe(this));
    }

    public void onResume()
    {
        super.onResume();
        Y2WheelHapticIsolation.enterRockbox(this, "onResume");
        Y2Marker.write(this, "RockboxActivity:onResume " + Y2BootState.describe(this));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SHOW_WHEN_LOCKED
                | WindowManager.LayoutParams.FLAG_TURN_SCREEN_ON);
        fullscreenLifecycleActive = true;
        /* setVisible() can reset decor System UI flags on this Android 4.4
         * vendor build, so visibility must be restored before fullscreen. */
        setVisible(true);
        applyFullscreenUi("onResume-after-visible");
        scheduleFullscreenReasserts("onResume");
        setServiceActivity(true);
        new Handler().postDelayed(new Runnable() {
            @Override
            public void run() {
                RockboxPCM.refreshBluetoothRoute("activity-resume");
            }
        }, 500L);
        if (framebufferAttached && Y2BootState.isUsbStorageWindowActive(this)) {
            new Handler().postDelayed(new Runnable() {
                @Override
                public void run() {
                    signalExistingActivityReady();
                }
            }, 100L);
        }
    }

    @Override
    protected void onPostResume()
    {
        super.onPostResume();
        applyFullscreenUi("onPostResume");
        scheduleFullscreenReasserts("onPostResume");
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus)
    {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyFullscreenUi("window-focus");
            scheduleFullscreenReasserts("window-focus");
        }
    }

    private void applyFullscreenUi(String reason)
    {
        getWindow().clearFlags(
                WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN
                | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN);
        View decor = getWindow().getDecorView();
        if (decor != null)
            decor.setSystemUiVisibility(Y2_FULLSCREEN_UI_FLAGS);
        Y2Marker.write(this,
                "RockboxActivity:fullscreen surface owner reason=" + reason
                + " requestedFlags=" + Y2_FULLSCREEN_UI_FLAGS
                + " observedFlags="
                + (decor == null ? -1 : decor.getSystemUiVisibility())
                + " windowFlags=" + getWindow().getAttributes().flags);
    }

    private void scheduleFullscreenReasserts(String reason)
    {
        fullscreenHandler.removeCallbacks(fullscreenReassert);
        fullscreenHandler.post(fullscreenReassert);
        fullscreenHandler.postDelayed(fullscreenReassert, 120L);
        fullscreenHandler.postDelayed(fullscreenReassert, 400L);
        fullscreenHandler.postDelayed(fullscreenReassert, 1000L);
        fullscreenHandler.postDelayed(fullscreenReassert, 1800L);
        Y2Marker.write(this,
                "RockboxActivity:fullscreen settle scheduled reason=" + reason);
    }

    private void signalExistingActivityReady() {
        if (!framebufferAttached || isFinishing())
            return;
        try {
            Intent ready = new Intent(this, Y2RouteShieldService.class);
            ready.setAction(Y2RouteShieldService.ACTION_ACTIVITY_READY);
            startService(ready);
            Y2Marker.write(this,
                    "RockboxActivity:existing framebuffer signalled to route shield");
        } catch (Throwable t) {
            Y2Marker.write(this,
                    "RockboxActivity:existing framebuffer signal failed", t);
        }
    }
    
    /* this is also called when the backlight goes off,
     * which is nice 
     */
    @Override
    protected void onPause() 
    {
        fullscreenLifecycleActive = false;
        fullscreenHandler.removeCallbacks(fullscreenReassert);
        Y2WheelHapticIsolation.leaveRockbox(this, "onPause");
        super.onPause();
        Y2Marker.write(this, "RockboxActivity:onPause " + Y2BootState.describe(this));
        /* this will cause the framebuffer's Surface to be destroyed, enabling
         * us to disable drawing */
        setVisible(false);
        Y2Marker.write(this, "RockboxActivity:onPause no foreground reassert in v41 "
                + Y2BootState.describe(this));
    }
    
    @Override
    protected void onStop() 
    {
        super.onStop();
        Y2Marker.write(this, "RockboxActivity:onStop " + Y2BootState.describe(this));
        setServiceActivity(false);
        Y2Marker.write(this, "RockboxActivity:onStop no foreground reassert in v41 "
                + Y2BootState.describe(this));
    }
    
    @Override
    protected void onDestroy() 
    {
        fullscreenLifecycleActive = false;
        fullscreenHandler.removeCallbacks(fullscreenReassert);
        Y2WheelHapticIsolation.leaveRockbox(this, "onDestroy");
        super.onDestroy();
        Y2Marker.write(this, "RockboxActivity:onDestroy " + Y2BootState.describe(this));
        setServiceActivity(false);
    }

}
