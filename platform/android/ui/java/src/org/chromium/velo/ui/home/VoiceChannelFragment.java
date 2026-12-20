// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.Manifest;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;

import org.chromium.velo.R;
import org.chromium.velo.VeloApplication;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.voice.VoiceCallController;
import org.chromium.velo.ui.BaseFragment;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** 语音房页面；只订阅 voice.state，媒体生命周期由 native VoiceSession 管理。 */
public class VoiceChannelFragment extends BaseFragment {
    private static final String TAG = "Velo";
    private static final String PREFS_NAME = "velo_voice_volume";

    public static final String ARG_CHANNEL_ID = "velo.voice.channel_id";
    public static final String ARG_CHANNEL_NAME = "velo.voice.channel_name";

    private String mChannelId = "";
    private String mChannelName = "";

    private LinearLayout mParticipants;
    private TextView mTitle;
    private TextView mStatus;
    private TextView mJoin;
    private TextView mLeave;
    private TextView mMute;
    private TextView mDeafen;
    private TextView mRoute;

    private boolean mJoined;
    private String mSelfUserId = "";
    private boolean mSelfCanManage;
    private boolean mMuted;
    private boolean mDeafened;
    private final Set<String> mAppliedVolumeUsers = new HashSet<>();
    private ActivityResultLauncher<String[]> mPermissionLauncher;
    private boolean mBluetoothPermissionAsked;
    private boolean mNotificationPermissionAsked;
    private boolean mAutoCycleRoute;
    private boolean mAutoCycleRouteDone;
    private int mAutoLeaveAfterMs;
    private boolean mAutoLeaveScheduled;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_voice_channel;
    }

    @Override
    protected void initView(@NonNull View root) {
        Bundle args = getArguments();
        mChannelId = args == null ? "" : args.getString(ARG_CHANNEL_ID, "");
        mChannelName = args == null ? "" : args.getString(ARG_CHANNEL_NAME, "");
        boolean autoJoin = false;
        if (getActivity() != null && getActivity().getIntent() != null) {
            android.content.Intent intent = getActivity().getIntent();
            if (mChannelId.isEmpty()) {
                mChannelId = intent.getStringExtra("velo_voice_channel_id");
                if (mChannelId == null) {
                    mChannelId = "";
                }
            }
            if (mChannelName.isEmpty()) {
                mChannelName = intent.getStringExtra("velo_voice_channel_name");
                if (mChannelName == null) {
                    mChannelName = "";
                }
            }
            autoJoin = intent.getBooleanExtra("velo_voice_auto_join", false);
            mAutoCycleRoute = intent.getBooleanExtra("velo_voice_auto_cycle_route", false);
            mAutoLeaveAfterMs = intent.getIntExtra("velo_voice_auto_leave_after_ms", 0);
        }
        mTitle = root.findViewById(R.id.voice_title);
        mStatus = root.findViewById(R.id.voice_status);
        mParticipants = root.findViewById(R.id.voice_participants);
        mJoin = root.findViewById(R.id.voice_join);
        mLeave = root.findViewById(R.id.voice_leave);
        mMute = root.findViewById(R.id.voice_mute);
        mDeafen = root.findViewById(R.id.voice_deafen);
        mRoute = root.findViewById(R.id.voice_route);
        mTitle.setText(mChannelName.isEmpty() ? "语音频道" : mChannelName);
        mStatus.setText("未加入");

        mPermissionLauncher =
                registerForActivityResult(
                        new ActivityResultContracts.RequestMultiplePermissions(),
                        result -> {
                            if (ContextCompat.checkSelfPermission(
                                            requireContext(),
                                            Manifest.permission.RECORD_AUDIO)
                                    == PackageManager.PERMISSION_GRANTED) {
                                joinVoice();
                            } else {
                                mStatus.setText("需要麦克风权限才能加入语音");
                            }
                        });

        mJoin.setOnClickListener(
                v -> {
                    if (mJoined) {
                        return;
                    }
                    if (!hasMicrophonePermission()
                            || needsBluetoothPermissionRequest()
                            || needsNotificationPermissionRequest()) {
                        requestJoinPermissions();
                        return;
                    }
                    joinVoice();
                });
        mLeave.setOnClickListener(v -> leaveVoice());
        mMute.setOnClickListener(
                v -> {
                    mMuted = !mMuted;
                    VeloRuntime runtime = runtime();
                    if (runtime != null) {
                        runtime.setVoiceMuted(mMuted);
                    }
                    updateControls();
                });
        mDeafen.setOnClickListener(
                v -> {
                    mDeafened = !mDeafened;
                    VeloRuntime runtime = runtime();
                    if (runtime != null) {
                        runtime.setVoiceDeafened(mDeafened);
                    }
                    updateControls();
                });
        mRoute.setOnClickListener(
                v -> {
                    VoiceCallController controller = voiceCallController();
                    if (controller != null) {
                        controller.cycleAudioRoute();
                    }
                });

        VeloRuntime runtime = runtime();
        if (runtime != null) {
            String json = runtime.getVoiceStateJson();
            if (json != null && !json.isEmpty() && !"{}".equals(json)) {
                applyVoiceState(json);
            }
        }
        if (autoJoin && !mChannelId.isEmpty()) {
            // Start after the activity reaches the foreground so Android 14+
            // foreground-service microphone restrictions are satisfied.
            root.post(
                    () -> {
                        if (!isAdded()) {
                            return;
                        }
                        if (hasMicrophonePermission()) {
                            joinVoice();
                        } else {
                            requestJoinPermissions();
                        }
                    });
        }
    }

    @Override
    public void onStart() {
        super.onStart();
        // Refresh once the fragment is subscribed: a fast join can complete
        // between initView() and onStart(), before the event listener is added.
        VeloRuntime runtime = runtime();
        if (runtime != null) {
            String json = runtime.getVoiceStateJson();
            if (json != null && !json.isEmpty() && !"{}".equals(json)) {
                applyVoiceState(json);
            }
        }
        refreshRouteLabel();
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if ("voice.state".equals(type)) {
            applyVoiceState(payload);
        } else if ("voice.route".equals(type)) {
            applyRoutePayload(payload);
        }
    }

    private void joinVoice() {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            mStatus.setText("运行时未就绪");
            return;
        }
        VoiceCallController controller = voiceCallController();
        if (controller != null) {
            controller.beginVoiceJoin(mChannelId, mChannelName);
        }
        mStatus.setText("正在连接语音…");
        runtime.joinVoice(mChannelId);
    }

    private boolean hasMicrophonePermission() {
        return ContextCompat.checkSelfPermission(
                        requireContext(), Manifest.permission.RECORD_AUDIO)
                == PackageManager.PERMISSION_GRANTED;
    }

    private boolean needsBluetoothPermissionRequest() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S || mBluetoothPermissionAsked) {
            return false;
        }
        return ContextCompat.checkSelfPermission(
                        requireContext(), Manifest.permission.BLUETOOTH_CONNECT)
                != PackageManager.PERMISSION_GRANTED;
    }

    private boolean needsNotificationPermissionRequest() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU
                || mNotificationPermissionAsked) {
            return false;
        }
        return ContextCompat.checkSelfPermission(
                        requireContext(), Manifest.permission.POST_NOTIFICATIONS)
                != PackageManager.PERMISSION_GRANTED;
    }

    private void requestJoinPermissions() {
        List<String> permissions = new ArrayList<>();
        if (!hasMicrophonePermission()) {
            permissions.add(Manifest.permission.RECORD_AUDIO);
        }
        if (needsBluetoothPermissionRequest()) {
            permissions.add(Manifest.permission.BLUETOOTH_CONNECT);
            mBluetoothPermissionAsked = true;
        }
        if (needsNotificationPermissionRequest()) {
            permissions.add(Manifest.permission.POST_NOTIFICATIONS);
            mNotificationPermissionAsked = true;
        }
        if (permissions.isEmpty()) {
            joinVoice();
            return;
        }
        mPermissionLauncher.launch(permissions.toArray(new String[0]));
    }

    @Nullable
    private VoiceCallController voiceCallController() {
        if (getActivity() == null) {
            return null;
        }
        VeloApplication app = (VeloApplication) getActivity().getApplication();
        return app.getVoiceCallController();
    }

    private void refreshRouteLabel() {
        VoiceCallController controller = voiceCallController();
        if (controller != null && mRoute != null) {
            mRoute.setText(controller.getRouteLabel());
        }
    }

    private void applyRoutePayload(String payload) {
        if (mRoute == null || payload == null || payload.isEmpty()) {
            return;
        }
        try {
            mRoute.setText(new JSONObject(payload).optString("label", "扬声器"));
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad voice.route payload");
        }
    }

    private void leaveVoice() {
        VeloRuntime runtime = runtime();
        if (runtime != null) {
            runtime.leaveVoice();
        }
        mJoined = false;
        mMuted = false;
        mDeafened = false;
        mParticipants.removeAllViews();
        mStatus.setText("未加入");
        updateControls();
    }

    private void applyVoiceState(String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            String state = root.optString("state", "");
            String channelId = root.optString("channel_id", "");
            mSelfUserId = root.optString("self_user_id", mSelfUserId);
            mSelfCanManage =
                    root.optBoolean("self_can_manage", mSelfCanManage);
            if (!mChannelId.isEmpty()
                    && !channelId.isEmpty()
                    && !mChannelId.equals(channelId)) {
                return;
            }
            if ("joining".equals(state)) {
                mJoined = false;
                mStatus.setText("正在连接语音…");
            } else if ("connected".equals(state)) {
                mJoined = true;
                mStatus.setText("已连接");
                if (mAutoCycleRoute && !mAutoCycleRouteDone) {
                    mAutoCycleRouteDone = true;
                    VoiceCallController controller = voiceCallController();
                    if (controller != null) {
                        controller.cycleAudioRoute();
                    }
                }
                if (mAutoLeaveAfterMs > 0 && !mAutoLeaveScheduled) {
                    mAutoLeaveScheduled = true;
                    mLeave.postDelayed(this::leaveVoice, mAutoLeaveAfterMs);
                }
            } else if ("reconnecting_signaling".equals(state) ||
                    "reconnecting_media".equals(state)) {
                mJoined = true;
                mStatus.setText("正在重连语音…");
            } else if ("left".equals(state)) {
                mJoined = false;
                mStatus.setText("未加入");
            } else if ("error".equals(state)) {
                mJoined = false;
                String message = root.optString("error_message", "语音连接失败");
                mStatus.setText(message);
            }
            renderParticipants(root.optJSONArray("participants"));
            updateControls();
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad voice.state payload");
        }
    }

    private void renderParticipants(@Nullable JSONArray participants) {
        mParticipants.removeAllViews();
        if (participants == null || participants.length() == 0) {
            TextView empty = new TextView(requireContext());
            empty.setText(mJoined ? "等待其他人加入" : "还没有参与者");
            empty.setTextColor(getResources().getColor(R.color.sk_muted, null));
            empty.setTextSize(12);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(24), 0, dp(24));
            mParticipants.addView(empty);
            return;
        }
        for (int i = 0; i < participants.length(); i++) {
            JSONObject participant = participants.optJSONObject(i);
            if (participant == null) {
                continue;
            }
            addParticipantView(participant);
        }
    }

    private void addParticipantView(JSONObject participant) {
        String userId = participant.optString("user_id", "");
        String name = participant.optString("display_name", userId);
        boolean selfMuted = participant.optBoolean("self_muted", false);
        boolean serverMuted = participant.optBoolean("server_muted", false);
        boolean speaking = participant.optBoolean("speaking", false);
        boolean deafened = participant.optBoolean("deafened", false);

        TextView row = new TextView(requireContext());
        String suffix;
        if (serverMuted) {
            suffix = " · 已被管理员禁言";
        } else if (selfMuted) {
            suffix = " · 已静音";
        } else if (deafened) {
            suffix = " · 已闭麦";
        } else if (speaking) {
            suffix = " · 说话中";
        } else {
            suffix = "";
        }
        row.setText(name + suffix);
        row.setTextSize(15);
        row.setTypeface(Typeface.DEFAULT, speaking ? Typeface.BOLD : Typeface.NORMAL);
        row.setTextColor(getResources().getColor(
                speaking ? R.color.sk_primary : R.color.sk_ink, null));
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(14), dp(14), dp(14), dp(14));
        row.setBackgroundResource(
                speaking ? R.drawable.bg_pill_soft : R.drawable.bg_card);
        LinearLayout.LayoutParams params =
                new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT,
                        LinearLayout.LayoutParams.WRAP_CONTENT);
        params.bottomMargin = dp(8);
        row.setLayoutParams(params);

        if (!userId.isEmpty() && !userId.equals(selfUserId())) {
            row.setOnLongClickListener(
                    v -> {
                        if (mSelfCanManage) {
                            showParticipantMenu(userId, name, serverMuted);
                        } else {
                            showVolumeDialog(userId, name);
                        }
                        return true;
                    });
            applySavedVolume(userId);
        }
        mParticipants.addView(row);
    }

    private void applySavedVolume(String userId) {
        if (mAppliedVolumeUsers.contains(userId)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            return;
        }
        SharedPreferences prefs =
                requireContext().getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        float volume = prefs.getFloat(userId, 1.0f);
        runtime.setParticipantVolume(userId, volume);
        mAppliedVolumeUsers.add(userId);
    }

    private void showParticipantMenu(String userId, String name, boolean serverMuted) {
        final boolean muted = serverMuted;
        String muteLabel = muted ? "解除禁言" : "禁言";
        new AlertDialog.Builder(requireContext())
                .setTitle(name)
                .setItems(
                        new String[] {"调整音量", muteLabel},
                        (dialog, which) -> {
                            if (which == 0) {
                                showVolumeDialog(userId, name);
                                return;
                            }
                            VeloRuntime runtime = runtime();
                            if (runtime != null) {
                                runtime.serverMuteVoice(userId, !muted);
                            }
                        })
                .show();
    }

    private void showVolumeDialog(String userId, String name) {
        SharedPreferences prefs =
                requireContext().getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        SeekBar seek = new SeekBar(requireContext());
        seek.setMax(100);
        seek.setProgress(Math.round(prefs.getFloat(userId, 1.0f) * 100));
        int padding = dp(20);
        seek.setPadding(padding, padding, padding, padding);
        new AlertDialog.Builder(requireContext())
                .setTitle("音量 · " + name)
                .setView(seek)
                .setNegativeButton("取消", null)
                .setPositiveButton(
                        "保存",
                        (dialog, which) -> {
                            float volume = seek.getProgress() / 100.0f;
                            prefs.edit().putFloat(userId, volume).apply();
                            VeloRuntime runtime = runtime();
                            if (runtime != null) {
                                runtime.setParticipantVolume(userId, volume);
                            }
                        })
                .show();
    }

    private String selfUserId() {
        return mSelfUserId;
    }

    private void updateControls() {
        mJoin.setVisibility(mJoined ? View.GONE : View.VISIBLE);
        mLeave.setVisibility(mJoined ? View.VISIBLE : View.GONE);
        mMute.setText(mMuted ? "取消静音" : "静音");
        mDeafen.setText(mDeafened ? "取消闭麦" : "闭麦");
        VoiceCallController controller = voiceCallController();
        boolean routeEnabled = controller != null && controller.isCallActive();
        mMute.setEnabled(mJoined);
        mDeafen.setEnabled(mJoined);
        mRoute.setEnabled(routeEnabled);
        mMute.setAlpha(mJoined ? 1.0f : 0.4f);
        mDeafen.setAlpha(mJoined ? 1.0f : 0.4f);
        mRoute.setAlpha(routeEnabled ? 1.0f : 0.4f);
        if (controller != null) {
            mRoute.setText(controller.getRouteLabel());
        }
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
