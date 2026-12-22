// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.voice;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.graphics.drawable.Icon;
import android.media.AudioAttributes;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;

import org.chromium.velo.R;
import org.chromium.velo.VeloApplication;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.NewPageActivity;
import org.chromium.velo.ui.home.VoiceChannelFragment;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;

/**
 * Android voice-call lifecycle controller.
 *
 * <p>Owns AudioFocus, communication audio mode/routing, foreground service and
 * the ongoing call notification. Native {@code VoiceSession} stays responsible
 * for signaling/media; this class only reacts to native {@code voice.state}
 * events and forwards platform controls back through {@link VeloRuntime}.
 */
public final class VoiceCallController implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";

    public static final String NOTIFICATION_CHANNEL_ID = "voice_call";
    public static final int NOTIFICATION_ID = 2001;

    private static final int REQUEST_OPEN = 1;
    private static final int REQUEST_LEAVE = 2;
    private static final int REQUEST_MUTE = 3;

    private final VeloApplication mApp;
    private final Context mContext;
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private final AudioManager mAudioManager;
    private final NotificationManager mNotificationManager;
    private final PowerManager mPowerManager;

    private VoiceCallService mService;
    private boolean mServiceStarted;
    private boolean mActive;
    private String mChannelId = "";
    private String mChannelName = "";
    private String mState = "idle";
    private int mParticipants;
    private boolean mSelfMuted;
    private boolean mSelfDeafened;
    private boolean mServerMuted;
    private boolean mFocusLost;

    private AudioFocusRequest mAudioFocusRequest;
    private boolean mHasAudioFocus;
    private boolean mAudioModeApplied;
    private int mPreviousAudioMode = AudioManager.MODE_NORMAL;

    private AudioDeviceInfo mSelectedDevice;
    private int mUserSelectedRouteType;
    private boolean mAudioDeviceCallbackRegistered;
    private PowerManager.WakeLock mWakeLock;

    private final AudioManager.OnAudioFocusChangeListener mFocusChangeListener =
            this::onAudioFocusChange;

    private final AudioDeviceCallback mAudioDeviceCallback =
            new AudioDeviceCallback() {
                @Override
                public void onAudioDevicesAdded(AudioDeviceInfo[] addedDevices) {
                    refreshRouteAfterDeviceChange();
                }

                @Override
                public void onAudioDevicesRemoved(AudioDeviceInfo[] removedDevices) {
                    refreshRouteAfterDeviceChange();
                }
            };

    public VoiceCallController(VeloApplication app) {
        mApp = app;
        mContext = app.getApplicationContext();
        mAudioManager = (AudioManager) mContext.getSystemService(Context.AUDIO_SERVICE);
        mNotificationManager =
                (NotificationManager) mContext.getSystemService(Context.NOTIFICATION_SERVICE);
        mPowerManager = (PowerManager) mContext.getSystemService(Context.POWER_SERVICE);
    }

    public void initialize() {
        if (mNotificationManager == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel channel =
                    new NotificationChannel(
                            NOTIFICATION_CHANNEL_ID,
                            "语音通话",
                            NotificationManager.IMPORTANCE_LOW);
            channel.setDescription("语音房间通话状态与控制");
            channel.setShowBadge(false);
            channel.setSound(null, null);
            channel.enableVibration(false);
            channel.setLockscreenVisibility(Notification.VISIBILITY_PUBLIC);
            mNotificationManager.createNotificationChannel(channel);
        }
    }

    public boolean isCallActive() {
        return mActive;
    }

    /** Called by the voice page immediately before native {@code voice.join}. */
    public void beginVoiceJoin(String channelId, String channelName) {
        if (channelId == null || channelId.isEmpty()) {
            return;
        }
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mMainHandler.post(() -> beginVoiceJoin(channelId, channelName));
            return;
        }
        if (mActive && channelId.equals(mChannelId)) {
            if (channelName != null && !channelName.isEmpty()) {
                mChannelName = channelName;
            }
            updateNotification();
            return;
        }
        if (mActive) {
            endCall("switch_channel");
        }
        mActive = true;
        mChannelId = channelId;
        mChannelName = channelName == null ? "" : channelName;
        mState = "joining";
        mParticipants = 0;
        mSelfMuted = false;
        mSelfDeafened = false;
        mServerMuted = false;
        mFocusLost = false;
        mHasAudioFocus = false;
        mUserSelectedRouteType = 0;
        mSelectedDevice = null;

        VeloLog.i(TAG, "[velo.voice] call begin channel=" + channelId);
        acquireWakeLock();
        registerAudioDeviceCallback();
        selectInitialRoute();
        requestAudioFocus();
        startForegroundService();
        updateNotification();
        dispatchRouteChanged();
    }

    public void onAppForeground() {
        if (!mActive) {
            return;
        }
        if (!mHasAudioFocus) {
            requestAudioFocus();
        } else {
            applyAudioHardware();
        }
    }

    @Override
    public void onEvent(String type, String payload) {
        if ("voice.state".equals(type)) {
            handleVoiceState(payload);
        } else if ("auth.state".equals(type)
                && payload != null
                && payload.contains("\"state\":\"logged_out\"")
                && mActive) {
            endCall("logged_out");
        }
    }

    public int onServiceStartCommand(
            VoiceCallService service, int startId, Intent intent) {
        mService = service;
        String action = intent == null ? null : intent.getAction();
        if (VoiceCallService.ACTION_LEAVE.equals(action)) {
            if (!mActive) {
                service.stopSelf(startId);
                return VoiceCallService.START_NOT_STICKY;
            }
            service.enterForeground(buildNotification());
            requestLeaveFromNotification();
            return VoiceCallService.START_NOT_STICKY;
        }
        if (VoiceCallService.ACTION_TOGGLE_MUTE.equals(action)) {
            if (!mActive) {
                service.stopSelf(startId);
                return VoiceCallService.START_NOT_STICKY;
            }
            service.enterForeground(buildNotification());
            toggleMuteFromNotification();
            return VoiceCallService.START_NOT_STICKY;
        }
        if (!mActive) {
            // ACTION_START came from startForegroundService(); always satisfy
            // the foreground promotion contract before stopping.
            service.enterForeground(buildNotification());
            service.stopSelf(startId);
            return VoiceCallService.START_NOT_STICKY;
        }
        service.enterForeground(buildNotification());
        return VoiceCallService.START_NOT_STICKY;
    }

    public void onServiceDestroyed(VoiceCallService service) {
        if (mService == service) {
            mService = null;
        }
        mServiceStarted = false;
    }

    public String getRouteLabel() {
        if (mSelectedDevice == null) {
            return "扬声器";
        }
        return deviceLabel(mSelectedDevice.getType());
    }

    /** Cycle through available communication output devices (speaker/earpiece/headset/BT/USB). */
    public void cycleAudioRoute() {
        if (!mActive) {
            return;
        }
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mMainHandler.post(this::cycleAudioRoute);
            return;
        }
        List<AudioDeviceInfo> devices = getAvailableRouteDevices();
        if (devices.size() <= 1) {
            return;
        }
        int currentIndex = -1;
        for (int i = 0; i < devices.size(); i++) {
            AudioDeviceInfo device = devices.get(i);
            if (mSelectedDevice != null
                    && device.getType() == mSelectedDevice.getType()
                    && device.getId() == mSelectedDevice.getId()) {
                currentIndex = i;
                break;
            }
        }
        if (currentIndex < 0 && mSelectedDevice != null) {
            for (int i = 0; i < devices.size(); i++) {
                if (devices.get(i).getType() == mSelectedDevice.getType()) {
                    currentIndex = i;
                    break;
                }
            }
        }
        int nextIndex = (currentIndex + 1) % devices.size();
        AudioDeviceInfo target = devices.get(nextIndex);
        mUserSelectedRouteType = target.getType();
        applySelectedDevice(target);
        VeloLog.i(
                TAG,
                "[velo.voice] route selected="
                        + deviceLabel(target.getType())
                        + " type="
                        + target.getType());
        updateNotification();
    }

    private void handleVoiceState(String payload) {
        if (payload == null || payload.isEmpty() || !mActive) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            String state = root.optString("state", "");
            if ("idle".equals(state) || "left".equals(state) || "error".equals(state)) {
                endCall("voice_" + state);
                return;
            }
            String channelId = root.optString("channel_id", "");
            if (!channelId.isEmpty()) {
                mChannelId = channelId;
            }
            mState = state;
            String selfUserId = root.optString("self_user_id", "");
            JSONArray participants = root.optJSONArray("participants");
            if (participants != null) {
                mParticipants = participants.length();
                for (int i = 0; i < participants.length(); i++) {
                    JSONObject participant = participants.optJSONObject(i);
                    if (participant == null
                            || !selfUserId.equals(participant.optString("user_id", ""))) {
                        continue;
                    }
                    mSelfMuted = participant.optBoolean("self_muted", mSelfMuted);
                    mServerMuted = participant.optBoolean("server_muted", mServerMuted);
                    mSelfDeafened = participant.optBoolean("deafened", mSelfDeafened);
                    break;
                }
            }
            if (mFocusLost) {
                // The native VoiceSession may have been created after the
                // initial focus change; keep it synchronized.
                notifyNativeAudioInterrupted(true);
            }
            if ("connected".equals(state)) {
                if (!mHasAudioFocus && !mFocusLost) {
                    requestAudioFocus();
                } else if (mHasAudioFocus) {
                    // Joining can take longer than AudioService's temporary
                    // mode-owner window; reassert mode/route once media starts.
                    applyAudioHardware();
                }
            }
            updateNotification();
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad voice.state for notification");
        }
    }

    private void requestLeaveFromNotification() {
        VeloRuntime runtime = mApp.getRuntime();
        if (runtime != null) {
            runtime.leaveVoice();
        }
        // Also stop the platform call state immediately: a notification hangup
        // may race with native audio-engine initialization before a session exists.
        endCall("notification_leave");
    }

    private void toggleMuteFromNotification() {
        if (mServerMuted) {
            VeloLog.i(TAG, "[velo.voice] mute ignored: server muted");
            return;
        }
        VeloRuntime runtime = mApp.getRuntime();
        if (runtime == null) {
            return;
        }
        boolean target = !mSelfMuted;
        runtime.setVoiceMuted(target);
        mSelfMuted = target;
        updateNotification();
    }

    private void requestAudioFocus() {
        if (mAudioManager == null || mHasAudioFocus) {
            applyAudioHardware();
            return;
        }
        if (mAudioFocusRequest == null) {
            AudioAttributes attributes =
                    new AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                            .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                            .build();
            mAudioFocusRequest =
                    new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                            .setAudioAttributes(attributes)
                            .setAcceptsDelayedFocusGain(false)
                            .setWillPauseWhenDucked(false)
                            .setOnAudioFocusChangeListener(mFocusChangeListener, mMainHandler)
                            .build();
        }
        int result = AudioManager.AUDIOFOCUS_REQUEST_FAILED;
        try {
            result = mAudioManager.requestAudioFocus(mAudioFocusRequest);
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.voice] requestAudioFocus failed: " + e);
        }
        if (result == AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            mHasAudioFocus = true;
            mFocusLost = false;
            VeloLog.i(TAG, "[velo.voice] audio focus granted");
            notifyNativeAudioInterrupted(false);
            applyAudioHardware();
        } else {
            mHasAudioFocus = false;
            mFocusLost = true;
            VeloLog.w(TAG, "[velo.voice] audio focus denied result=" + result);
            notifyNativeAudioInterrupted(true);
        }
        updateNotification();
    }

    private void abandonAudioFocus() {
        if (mAudioManager != null && mAudioFocusRequest != null) {
            try {
                mAudioManager.abandonAudioFocusRequest(mAudioFocusRequest);
            } catch (RuntimeException e) {
                VeloLog.w(TAG, "[velo.voice] abandonAudioFocus failed: " + e);
            }
        }
        mAudioFocusRequest = null;
        mHasAudioFocus = false;
    }

    private void onAudioFocusChange(int focusChange) {
        if (!mActive) {
            return;
        }
        VeloLog.i(TAG, "[velo.voice] audio focus change=" + focusChange);
        switch (focusChange) {
            case AudioManager.AUDIOFOCUS_GAIN:
                {
                    boolean wasLost = mFocusLost || !mHasAudioFocus;
                    mHasAudioFocus = true;
                    mFocusLost = false;
                    if (wasLost) {
                        notifyNativeAudioInterrupted(false);
                    }
                    applyAudioHardware();
                    break;
                }
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT:
                if (!mFocusLost) {
                    mFocusLost = true;
                    notifyNativeAudioInterrupted(true);
                }
                break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK:
                // Keep voice communication audible; short media/navigation
                // prompts should not pause the call.
                VeloLog.i(TAG, "[velo.voice] duck request ignored for voice call");
                break;
            case AudioManager.AUDIOFOCUS_LOSS:
                if (!mFocusLost) {
                    mFocusLost = true;
                    notifyNativeAudioInterrupted(true);
                }
                abandonAudioFocus();
                releaseAudioHardware();
                break;
            default:
                break;
        }
        updateNotification();
    }

    private void notifyNativeAudioInterrupted(boolean interrupted) {
        VeloRuntime runtime = mApp.getRuntime();
        if (runtime != null) {
            runtime.setVoiceAudioInterrupted(interrupted);
        }
    }

    private void applyAudioHardware() {
        if (!mActive || mAudioManager == null || !mHasAudioFocus) {
            return;
        }
        try {
            if (!mAudioModeApplied) {
                mPreviousAudioMode = mAudioManager.getMode();
                mAudioManager.setMode(AudioManager.MODE_IN_COMMUNICATION);
                mAudioModeApplied = true;
            }
            if (mSelectedDevice != null) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                    if (!mAudioManager.setCommunicationDevice(mSelectedDevice)) {
                        VeloLog.w(
                                TAG,
                                "[velo.voice] setCommunicationDevice failed type="
                                        + mSelectedDevice.getType());
                    } else {
                        VeloLog.i(
                                TAG,
                                "[velo.voice] route applied label="
                                        + deviceLabel(mSelectedDevice.getType())
                                        + " type="
                                        + mSelectedDevice.getType());
                    }
                } else {
                    mAudioManager.setSpeakerphoneOn(
                            mSelectedDevice.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER);
                }
            } else if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
                mAudioManager.setSpeakerphoneOn(true);
            }
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.voice] apply audio route failed: " + e);
        }
    }

    private void releaseAudioHardware() {
        if (mAudioManager == null) {
            return;
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                mAudioManager.clearCommunicationDevice();
            } else {
                mAudioManager.setSpeakerphoneOn(false);
            }
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.voice] clear route failed: " + e);
        }
        if (mAudioModeApplied) {
            try {
                mAudioManager.setMode(mPreviousAudioMode);
            } catch (RuntimeException e) {
                VeloLog.w(TAG, "[velo.voice] restore audio mode failed: " + e);
            }
            mAudioModeApplied = false;
        }
    }

    private void selectInitialRoute() {
        List<AudioDeviceInfo> devices = getAvailableRouteDevices();
        AudioDeviceInfo device = chooseDefaultDevice(devices);
        mSelectedDevice = device;
        if (mHasAudioFocus) {
            applyAudioHardware();
        }
    }

    private void refreshRouteAfterDeviceChange() {
        if (!mActive) {
            return;
        }
        List<AudioDeviceInfo> devices = getAvailableRouteDevices();
        AudioDeviceInfo target = null;
        if (mUserSelectedRouteType != 0) {
            target = findDeviceByType(devices, mUserSelectedRouteType);
            if (target == null) {
                mUserSelectedRouteType = 0;
            }
        }
        if (target == null) {
            target = chooseDefaultDevice(devices);
        }
        if (!sameDevice(target, mSelectedDevice)) {
            applySelectedDevice(target);
            updateNotification();
        }
    }

    private void applySelectedDevice(AudioDeviceInfo device) {
        mSelectedDevice = device;
        if (mHasAudioFocus) {
            applyAudioHardware();
        }
        dispatchRouteChanged();
    }

    private List<AudioDeviceInfo> getAvailableRouteDevices() {
        List<AudioDeviceInfo> result = new ArrayList<>();
        if (mAudioManager == null) {
            return result;
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                result.addAll(mAudioManager.getAvailableCommunicationDevices());
            } else {
                AudioDeviceInfo[] devices =
                        mAudioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS);
                for (AudioDeviceInfo device : devices) {
                    if (isRouteDeviceType(device.getType())) {
                        result.add(device);
                    }
                }
            }
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.voice] enumerate audio devices failed: " + e);
        }
        Collections.sort(
                result,
                Comparator.comparingInt(device -> cycleRank(device.getType())));
        return result;
    }

    private static boolean isRouteDeviceType(int type) {
        return type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
                || type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE
                || type == AudioDeviceInfo.TYPE_WIRED_HEADSET
                || type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES
                || type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
                || type == AudioDeviceInfo.TYPE_BLE_HEADSET
                || type == AudioDeviceInfo.TYPE_BLE_SPEAKER
                || type == AudioDeviceInfo.TYPE_USB_HEADSET
                || type == AudioDeviceInfo.TYPE_USB_DEVICE;
    }

    private static int cycleRank(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER:
                return 0;
            case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE:
                return 1;
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
                return 2;
            case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
                return 3;
            case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_BLE_SPEAKER:
                return 4;
            case AudioDeviceInfo.TYPE_USB_HEADSET:
            case AudioDeviceInfo.TYPE_USB_DEVICE:
                return 5;
            default:
                return 6;
        }
    }

    private static int autoRank(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
                return 0;
            case AudioDeviceInfo.TYPE_USB_HEADSET:
            case AudioDeviceInfo.TYPE_USB_DEVICE:
                return 1;
            case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
                return 2;
            case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_BLE_SPEAKER:
                return 3;
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER:
                return 4;
            case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE:
                return 5;
            default:
                return 6;
        }
    }

    private static AudioDeviceInfo chooseDefaultDevice(List<AudioDeviceInfo> devices) {
        AudioDeviceInfo best = null;
        int bestRank = Integer.MAX_VALUE;
        for (AudioDeviceInfo device : devices) {
            int rank = autoRank(device.getType());
            if (rank < bestRank) {
                bestRank = rank;
                best = device;
            }
        }
        return best;
    }

    private static AudioDeviceInfo findDeviceByType(
            List<AudioDeviceInfo> devices, int type) {
        for (AudioDeviceInfo device : devices) {
            if (device.getType() == type) {
                return device;
            }
        }
        return null;
    }

    private static boolean sameDevice(AudioDeviceInfo a, AudioDeviceInfo b) {
        if (a == null) {
            return b == null;
        }
        if (b == null) {
            return false;
        }
        return a.getId() == b.getId() && a.getType() == b.getType();
    }

    private static String deviceLabel(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE:
                return "听筒";
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER:
                return "扬声器";
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
                return "耳机";
            case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
            case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_BLE_SPEAKER:
                return "蓝牙";
            case AudioDeviceInfo.TYPE_USB_HEADSET:
            case AudioDeviceInfo.TYPE_USB_DEVICE:
                return "USB";
            default:
                return "音频设备";
        }
    }

    private void registerAudioDeviceCallback() {
        if (mAudioDeviceCallbackRegistered || mAudioManager == null) {
            return;
        }
        try {
            mAudioManager.registerAudioDeviceCallback(mAudioDeviceCallback, mMainHandler);
            mAudioDeviceCallbackRegistered = true;
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.voice] registerAudioDeviceCallback failed: " + e);
        }
    }

    private void unregisterAudioDeviceCallback() {
        if (!mAudioDeviceCallbackRegistered || mAudioManager == null) {
            return;
        }
        try {
            mAudioManager.unregisterAudioDeviceCallback(mAudioDeviceCallback);
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.voice] unregisterAudioDeviceCallback failed: " + e);
        }
        mAudioDeviceCallbackRegistered = false;
    }

    private void acquireWakeLock() {
        if (mWakeLock != null || mPowerManager == null) {
            return;
        }
        mWakeLock =
                mPowerManager.newWakeLock(
                        PowerManager.PARTIAL_WAKE_LOCK, "velo:voice-call");
        mWakeLock.setReferenceCounted(false);
        mWakeLock.acquire();
    }

    private void releaseWakeLock() {
        if (mWakeLock != null) {
            if (mWakeLock.isHeld()) {
                mWakeLock.release();
            }
            mWakeLock = null;
        }
    }

    private void startForegroundService() {
        Intent intent = new Intent(mContext, VoiceCallService.class);
        intent.setAction(VoiceCallService.ACTION_START);
        mServiceStarted = true;
        try {
            VeloLog.i(TAG, "[velo.voice] starting foreground service");
            mContext.startForegroundService(intent);
        } catch (RuntimeException e) {
            VeloLog.e(TAG, "[velo.voice] startForegroundService failed: " + e);
            mServiceStarted = false;
        }
    }

    private void endCall(String reason) {
        if (!mActive && !mServiceStarted && mService == null) {
            return;
        }
        VeloLog.i(TAG, "[velo.voice] call end reason=" + reason);
        mActive = false;
        mState = "idle";
        abandonAudioFocus();
        releaseAudioHardware();
        unregisterAudioDeviceCallback();
        releaseWakeLock();

        if (mService != null) {
            mService.leaveForeground();
            mService.stopSelf();
            mService = null;
        } else if (mServiceStarted) {
            try {
                mContext.stopService(new Intent(mContext, VoiceCallService.class));
            } catch (RuntimeException e) {
                VeloLog.w(TAG, "[velo.voice] stopService failed: " + e);
            }
        }
        mServiceStarted = false;
        if (mNotificationManager != null) {
            mNotificationManager.cancel(NOTIFICATION_ID);
        }
        mChannelId = "";
        mChannelName = "";
        mParticipants = 0;
        mSelfMuted = false;
        mSelfDeafened = false;
        mServerMuted = false;
        mFocusLost = false;
        mSelectedDevice = null;
        mUserSelectedRouteType = 0;
        dispatchRouteChanged();
    }

    private void dispatchRouteChanged() {
        JSONObject payload = new JSONObject();
        try {
            payload.put("label", getRouteLabel());
            payload.put("active", mActive);
        } catch (JSONException e) {
            // Cannot happen for primitive values.
        }
        mApp.dispatchLocalEvent("voice.route", payload.toString());
    }

    private void updateNotification() {
        if (!mActive) {
            return;
        }
        Notification notification = buildNotification();
        if (mService != null) {
            mService.enterForeground(notification);
        }
    }

    private Notification buildNotification() {
        String title = mChannelName.isEmpty() ? "语音通话" : mChannelName;
        StringBuilder text = new StringBuilder();
        switch (mState) {
            case "joining":
                text.append("正在连接语音…");
                break;
            case "connected":
                text.append("已连接");
                break;
            case "reconnecting_signaling":
            case "reconnecting_media":
                text.append("正在重连语音…");
                break;
            default:
                text.append("语音中");
                break;
        }
        if (mParticipants > 0) {
            text.append(" · ").append(mParticipants).append(" 人在麦");
        }
        if (mFocusLost) {
            text.append(" · 音频被其他应用占用");
        }
        if (mServerMuted) {
            text.append(" · 已被禁言");
        } else if (mSelfMuted) {
            text.append(" · 已静音");
        }
        if (mSelfDeafened) {
            text.append(" · 已闭麦");
        }

        Intent openIntent = new Intent(mContext, NewPageActivity.class);
        openIntent.putExtra(
                NewPageActivity.EXTRA_FRAGMENT, VoiceChannelFragment.class.getName());
        openIntent.putExtra("velo_voice_channel_id", mChannelId);
        openIntent.putExtra("velo_voice_channel_name", mChannelName);
        // NewPageActivity hosts every secondary page via Fragment extras, so
        // do not use CLEAR_TOP/SINGLE_TOP here or an existing text page could
        // swallow the intent and remain visible.
        openIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        PendingIntent openPendingIntent =
                PendingIntent.getActivity(
                        mContext,
                        REQUEST_OPEN,
                        openIntent,
                        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);

        Intent leaveIntent = new Intent(mContext, VoiceCallService.class);
        leaveIntent.setAction(VoiceCallService.ACTION_LEAVE);
        PendingIntent leavePendingIntent =
                PendingIntent.getService(
                        mContext,
                        REQUEST_LEAVE,
                        leaveIntent,
                        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);

        Intent muteIntent = new Intent(mContext, VoiceCallService.class);
        muteIntent.setAction(VoiceCallService.ACTION_TOGGLE_MUTE);
        PendingIntent mutePendingIntent =
                PendingIntent.getService(
                        mContext,
                        REQUEST_MUTE,
                        muteIntent,
                        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);

        Notification.Builder builder =
                new Notification.Builder(mContext, NOTIFICATION_CHANNEL_ID)
                        .setSmallIcon(R.drawable.ic_notification)
                        .setContentTitle(title)
                        .setContentText(text.toString())
                        .setStyle(new Notification.BigTextStyle().bigText(text.toString()))
                        .setCategory(Notification.CATEGORY_CALL)
                        .setVisibility(Notification.VISIBILITY_PUBLIC)
                        .setOngoing(true)
                        .setOnlyAlertOnce(true)
                        .setShowWhen(false)
                        .setContentIntent(openPendingIntent)
                        .addAction(
                                new Notification.Action.Builder(
                                                Icon.createWithResource(mContext, R.drawable.ic_mic),
                                                mServerMuted
                                                        ? "已禁言"
                                                        : (mSelfMuted ? "取消静音" : "静音"),
                                                mutePendingIntent)
                                        .build())
                        .addAction(
                                new Notification.Action.Builder(
                                                Icon.createWithResource(mContext, R.drawable.ic_phone),
                                                "挂断",
                                                leavePendingIntent)
                                        .build());
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            builder.setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE);
        }
        return builder.build();
    }
}
