// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.voice;

import android.app.Notification;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;

import org.chromium.velo.VeloApplication;

/**
 * Foreground service that keeps the process and WebRTC audio session alive
 * while a voice call is active, including screen-off/background operation.
 *
 * <p>The controller owns call state; this service only owns the foreground
 * notification lifecycle and forwards notification actions to the controller.
 */
public class VoiceCallService extends Service {
    public static final String ACTION_START = "org.chromium.velo.voice.action.START";
    public static final String ACTION_LEAVE = "org.chromium.velo.voice.action.LEAVE";
    public static final String ACTION_TOGGLE_MUTE =
            "org.chromium.velo.voice.action.TOGGLE_MUTE";

    private VoiceCallController mController;

    @Override
    public void onCreate() {
        super.onCreate();
        mController = ((VeloApplication) getApplication()).getVoiceCallController();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (mController == null) {
            stopSelf();
            return START_NOT_STICKY;
        }
        return mController.onServiceStartCommand(this, startId, intent);
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onDestroy() {
        leaveForeground();
        if (mController != null) {
            mController.onServiceDestroyed(this);
        }
        super.onDestroy();
    }

    /** Promote this service to foreground with the current call notification. */
    public void enterForeground(Notification notification) {
        int type = 0;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            type = ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(VoiceCallController.NOTIFICATION_ID, notification, type);
        } else {
            startForeground(VoiceCallController.NOTIFICATION_ID, notification);
        }
    }

    /** Remove the foreground notification before stopping the service. */
    public void leaveForeground() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            stopForeground(STOP_FOREGROUND_REMOVE);
        } else {
            stopForeground(true);
        }
    }
}
