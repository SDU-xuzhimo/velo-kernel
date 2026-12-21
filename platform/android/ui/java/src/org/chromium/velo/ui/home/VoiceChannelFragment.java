// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.Manifest;
import android.app.Dialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Space;
import android.widget.TextView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.core.graphics.drawable.RoundedBitmapDrawable;
import androidx.core.graphics.drawable.RoundedBitmapDrawableFactory;

import org.chromium.velo.R;
import org.chromium.velo.VeloApplication;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.voice.VoiceCallController;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** 语音房页面：舞台 + 控制坞 + 成员操作面板。媒体生命周期由 native VoiceSession 管理。 */
public class VoiceChannelFragment extends BaseFragment {
    private static final String TAG = "Velo";
    private static final String PREFS_NAME = "velo_voice_volume";

    public static final String ARG_CHANNEL_ID = "velo.voice.channel_id";
    public static final String ARG_CHANNEL_NAME = "velo.voice.channel_name";

    private static final int COLOR_MUTED = Color.parseColor("#7D8499");
    private static final int COLOR_PRIMARY = Color.parseColor("#4F5BD5");
    private static final int COLOR_GREEN = Color.parseColor("#1FAE84");
    private static final int COLOR_GREEN_TEXT = Color.parseColor("#12805F");
    private static final int COLOR_AMBER = Color.parseColor("#A7630F");
    private static final int COLOR_RED = Color.parseColor("#B34A5A");

    private static final int[][] AVATAR_GRADIENTS = new int[][] {
        {0xFF7C6CFF, 0xFF4F5BD5},
        {0xFF38BDF8, 0xFF2563EB},
        {0xFFFDA56E, 0xFFEF6AA8},
        {0xFF65E0B4, 0xFF169F78},
    };

    private String mChannelId = "";
    private String mChannelName = "";

    private ImageView mBack;
    private TextView mTitle;
    private TextView mSubtitle;
    private LinearLayout mStatusPill;
    private View mStatusDot;
    private TextView mStatus;
    private LinearLayout mReconnectBanner;
    private TextView mStageCount;
    private ScrollView mParticipantsScroll;
    private LinearLayout mParticipants;
    private LinearLayout mJoinDock;
    private LinearLayout mControlDock;
    private TextView mJoin;
    private LinearLayout mMuteDock;
    private LinearLayout mDeafenDock;
    private LinearLayout mRouteDock;
    private LinearLayout mLeaveDock;
    private FrameLayout mMuteCircle;
    private FrameLayout mDeafenCircle;
    private FrameLayout mRouteCircle;
    private FrameLayout mLeaveCircle;
    private ImageView mMuteIcon;
    private ImageView mDeafenIcon;
    private ImageView mRouteIcon;
    private ImageView mLeaveIcon;
    private TextView mMute;
    private TextView mDeafen;
    private TextView mRoute;
    private TextView mLeave;

    private boolean mJoined;
    private boolean mConnecting;
    private String mUiState = "idle";
    private String mSelfUserId = "";
    private boolean mSelfCanManage;
    private boolean mMuted;
    private boolean mDeafened;
    private String mErrorMessage = "";

    private final List<ParticipantUi> mJoinedParticipants = new ArrayList<>();
    private final List<ParticipantUi> mChannelParticipants = new ArrayList<>();
    private final Set<String> mAppliedVolumeUsers = new HashSet<>();

    private ActivityResultLauncher<String[]> mPermissionLauncher;
    private boolean mBluetoothPermissionAsked;
    private boolean mNotificationPermissionAsked;
    private boolean mAutoCycleRoute;
    private boolean mAutoCycleRouteDone;
    private int mAutoLeaveAfterMs;
    private boolean mAutoLeaveScheduled;

    private final Map<String, List<TextView>> mAvatarViews = new HashMap<>();
    private final Map<String, String> mAvatarPaths = new HashMap<>();
    private final Set<String> mAvatarRequested = new HashSet<>();
    private final Set<String> mAvatarLoading = new HashSet<>();
    private final Map<Long, String> mAvatarDownloads = new HashMap<>();
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService mImageExecutor = Executors.newSingleThreadExecutor();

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

        mBack = root.findViewById(R.id.voice_back);
        mTitle = root.findViewById(R.id.voice_title);
        mSubtitle = root.findViewById(R.id.voice_subtitle);
        mStatusPill = root.findViewById(R.id.voice_status_pill);
        mStatusDot = root.findViewById(R.id.voice_status_dot);
        mStatus = root.findViewById(R.id.voice_status);
        mReconnectBanner = root.findViewById(R.id.voice_reconnect_banner);
        mStageCount = root.findViewById(R.id.voice_stage_count);
        mParticipantsScroll = root.findViewById(R.id.voice_participants_scroll);
        mParticipants = root.findViewById(R.id.voice_participants);
        mJoinDock = root.findViewById(R.id.voice_join_dock);
        mControlDock = root.findViewById(R.id.voice_control_dock);
        mJoin = root.findViewById(R.id.voice_join);
        mMuteDock = root.findViewById(R.id.voice_mute_dock);
        mDeafenDock = root.findViewById(R.id.voice_deafen_dock);
        mRouteDock = root.findViewById(R.id.voice_route_dock);
        mLeaveDock = root.findViewById(R.id.voice_leave_dock);
        mMuteCircle = root.findViewById(R.id.voice_mute_circle);
        mDeafenCircle = root.findViewById(R.id.voice_deafen_circle);
        mRouteCircle = root.findViewById(R.id.voice_route_circle);
        mLeaveCircle = root.findViewById(R.id.voice_leave_circle);
        mMuteIcon = root.findViewById(R.id.voice_mute_icon);
        mDeafenIcon = root.findViewById(R.id.voice_deafen_icon);
        mRouteIcon = root.findViewById(R.id.voice_route_icon);
        mLeaveIcon = root.findViewById(R.id.voice_leave_icon);
        mMute = root.findViewById(R.id.voice_mute);
        mDeafen = root.findViewById(R.id.voice_deafen);
        mRoute = root.findViewById(R.id.voice_route);
        mLeave = root.findViewById(R.id.voice_leave);

        mTitle.setText(mChannelName.isEmpty() ? "语音频道" : mChannelName);
        mParticipantsScroll.addOnLayoutChangeListener(
                (v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
                    int height = bottom - top;
                    if (height > 0 && mParticipants.getMinimumHeight() != height) {
                        mParticipants.setMinimumHeight(height);
                    }
                });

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
                                mStatus.setText("需要麦克风权限");
                            }
                        });

        mBack.setOnClickListener(v -> requireActivity().finish());
        mJoin.setOnClickListener(
                v -> {
                    if (mJoined || mConnecting) {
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
        mLeaveDock.setOnClickListener(v -> leaveVoice());
        mMuteDock.setOnClickListener(
                v -> {
                    if (!mJoined) {
                        return;
                    }
                    mMuted = !mMuted;
                    VeloRuntime runtime = runtime();
                    if (runtime != null) {
                        runtime.setVoiceMuted(mMuted);
                    }
                    updateControls();
                });
        mDeafenDock.setOnClickListener(
                v -> {
                    if (!mJoined) {
                        return;
                    }
                    mDeafened = !mDeafened;
                    VeloRuntime runtime = runtime();
                    if (runtime != null) {
                        runtime.setVoiceDeafened(mDeafened);
                    }
                    updateControls();
                });
        mRouteDock.setOnClickListener(
                v -> {
                    VoiceCallController controller = voiceCallController();
                    if (controller != null) {
                        controller.cycleAudioRoute();
                    }
                });

        applyVoiceStateFromRuntime();
        applyChannelsPayload(app().getLastRoomChannelsJson());
        updateAll();
        if (autoJoin && !mChannelId.isEmpty()) {
            root.post(
                    () -> {
                        if (!isAdded() || mJoined || mConnecting) {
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
        applyVoiceStateFromRuntime();
        applyChannelsPayload(app().getLastRoomChannelsJson());
        refreshRouteLabel();
        updateAll();
    }

    @Override
    public void onDestroy() {
        mImageExecutor.shutdownNow();
        super.onDestroy();
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
            case "voice.state":
                applyVoiceState(payload);
                break;
            case "voice.route":
                applyRoutePayload(payload);
                break;
            case "room.channels":
                applyChannelsPayload(payload);
                break;
            case "download.completed":
                handleDownloadCompleted(payload);
                break;
            case "download.failed":
                handleDownloadFailed(payload);
                break;
            default:
                break;
        }
    }

    private void applyVoiceStateFromRuntime() {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            return;
        }
        String json = runtime.getVoiceStateJson();
        if (json != null && !json.isEmpty() && !"{}".equals(json)) {
            applyVoiceState(json);
        }
    }

    private void joinVoice() {
        if (mJoined || mConnecting) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            mSubtitle.setText("运行时未就绪");
            return;
        }
        VoiceCallController controller = voiceCallController();
        if (controller != null) {
            controller.beginVoiceJoin(mChannelId, mChannelName);
        }
        mConnecting = true;
        mUiState = "joining";
        mErrorMessage = "";
        updateAll();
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
        mConnecting = false;
        mUiState = "left";
        mMuted = false;
        mDeafened = false;
        mJoinedParticipants.clear();
        mAppliedVolumeUsers.clear();
        updateAll();
    }

    private void applyVoiceState(String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            String state = root.optString("state", "");
            String channelId = root.optString("channel_id", "");
            String selfUserId = root.optString("self_user_id", mSelfUserId);
            if (!selfUserId.isEmpty()) {
                mSelfUserId = selfUserId;
            }
            mSelfCanManage =
                    root.optBoolean("self_can_manage", mSelfCanManage);
            if (!mChannelId.isEmpty()
                    && !channelId.isEmpty()
                    && !mChannelId.equals(channelId)) {
                return;
            }
            mUiState = state.isEmpty() ? "idle" : state;
            mErrorMessage = root.optString("error_message", "");
            if ("connected".equals(mUiState) || "reconnecting_signaling".equals(mUiState)
                    || "reconnecting_media".equals(mUiState)) {
                mJoined = true;
                mConnecting = false;
            } else if ("joining".equals(mUiState)) {
                mJoined = false;
                mConnecting = true;
            } else {
                mJoined = false;
                mConnecting = false;
            }
            if ("joining".equals(mUiState) || "left".equals(mUiState)
                    || "error".equals(mUiState)) {
                mAppliedVolumeUsers.clear();
            }

            List<ParticipantUi> parsed = parseParticipants(root.optJSONArray("participants"));
            if (mJoined || mConnecting) {
                mJoinedParticipants.clear();
                mJoinedParticipants.addAll(parsed);
                syncSelfState(parsed);
            } else {
                mJoinedParticipants.clear();
            }
            if ("connected".equals(mUiState)) {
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
            }
            updateAll();
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad voice.state payload");
        }
    }

    private void applyChannelsPayload(@Nullable String payload) {
        if (payload == null || payload.isEmpty() || mChannelId.isEmpty()) {
            return;
        }
        try {
            JSONArray channels = new JSONObject(payload).optJSONArray("channels");
            if (channels == null) {
                return;
            }
            for (int i = 0; i < channels.length(); i++) {
                JSONObject channel = channels.optJSONObject(i);
                if (channel == null) {
                    continue;
                }
                if (!mChannelId.equals(channel.optString("id", ""))) {
                    continue;
                }
                JSONObject voice = channel.optJSONObject("voice");
                List<ParticipantUi> parsed =
                        voice == null
                                ? new ArrayList<>()
                                : parseParticipants(voice.optJSONArray("participants"));
                mChannelParticipants.clear();
                mChannelParticipants.addAll(parsed);
                if (!mJoined && !mConnecting) {
                    updateAll();
                }
                return;
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad room.channels payload");
        }
    }

    private List<ParticipantUi> parseParticipants(@Nullable JSONArray array) {
        List<ParticipantUi> result = new ArrayList<>();
        if (array == null) {
            return result;
        }
        for (int i = 0; i < array.length(); i++) {
            JSONObject source = array.optJSONObject(i);
            if (source == null) {
                continue;
            }
            ParticipantUi participant = ParticipantUi.from(source);
            if (!participant.userId.isEmpty()) {
                result.add(participant);
            }
        }
        return result;
    }

    private void syncSelfState(List<ParticipantUi> participants) {
        if (mSelfUserId.isEmpty()) {
            return;
        }
        for (ParticipantUi participant : participants) {
            if (!mSelfUserId.equals(participant.userId)) {
                continue;
            }
            mMuted = participant.selfMuted;
            mDeafened = participant.deafened;
            return;
        }
    }

    private void updateAll() {
        updateStatusUi();
        updateControls();
        renderParticipants();
        updateHeaderTexts();
    }

    private void updateStatusUi() {
        String label;
        if ("connected".equals(mUiState)) {
            label = "已连接";
            mStatusPill.setBackgroundResource(R.drawable.bg_voice_status_green);
            mStatusDot.setBackgroundResource(R.drawable.bg_voice_dot_green);
            mStatus.setTextColor(COLOR_GREEN_TEXT);
        } else if ("joining".equals(mUiState)) {
            label = "连接中";
            mStatusPill.setBackgroundResource(R.drawable.bg_voice_status_primary);
            mStatusDot.setBackgroundResource(R.drawable.bg_voice_dot_primary);
            mStatus.setTextColor(COLOR_PRIMARY);
        } else if ("reconnecting_signaling".equals(mUiState)
                || "reconnecting_media".equals(mUiState)) {
            label = "重连中";
            mStatusPill.setBackgroundResource(R.drawable.bg_voice_status_amber);
            mStatusDot.setBackgroundResource(R.drawable.bg_voice_dot_amber);
            mStatus.setTextColor(COLOR_AMBER);
        } else if ("error".equals(mUiState)) {
            label = "连接失败";
            mStatusPill.setBackgroundResource(R.drawable.bg_voice_status_red);
            mStatusDot.setBackgroundResource(R.drawable.bg_voice_dot_red);
            mStatus.setTextColor(COLOR_RED);
        } else {
            label = "未加入";
            mStatusPill.setBackgroundResource(R.drawable.bg_voice_status_gray);
            mStatusDot.setBackgroundResource(R.drawable.bg_voice_dot_gray);
            mStatus.setTextColor(COLOR_MUTED);
        }
        if ("error".equals(mUiState) && !mErrorMessage.isEmpty()) {
            label = "连接失败";
        }
        mStatus.setText(label);
        boolean reconnecting = "reconnecting_signaling".equals(mUiState)
                || "reconnecting_media".equals(mUiState);
        mReconnectBanner.setVisibility(reconnecting ? View.VISIBLE : View.GONE);
    }

    private void updateHeaderTexts() {
        List<ParticipantUi> displayed = displayedParticipants();
        int count = displayed.size();
        if ("error".equals(mUiState)) {
            mSubtitle.setText(mErrorMessage.isEmpty() ? "语音连接失败" : mErrorMessage);
        } else if ("joining".equals(mUiState)) {
            mSubtitle.setText("正在连接语音…");
        } else {
            mSubtitle.setText("语音频道 · " + count + " 人在麦");
        }
        int speakingCount = 0;
        for (ParticipantUi p : displayed) {
            if (p.speaking && !p.selfMuted && !p.serverMuted && !p.deafened
                    && !"reconnecting".equals(p.connectionState)) {
                speakingCount++;
            }
        }
        if ("error".equals(mUiState)) {
            mStageCount.setText("连接失败");
        } else if ("reconnecting_signaling".equals(mUiState)
                || "reconnecting_media".equals(mUiState)) {
            mStageCount.setText("连接恢复中");
        } else if (speakingCount > 0) {
            mStageCount.setText(speakingCount + " 人正在说话");
        } else {
            mStageCount.setText(count + " 人在麦");
        }
    }

    private List<ParticipantUi> displayedParticipants() {
        if ("error".equals(mUiState)) {
            return Collections.emptyList();
        }
        if (mJoined || mConnecting) {
            return mJoinedParticipants;
        }
        return mChannelParticipants;
    }

    private void renderParticipants() {
        if (mParticipants == null) {
            return;
        }
        mParticipants.removeAllViews();
        mAvatarViews.clear();
        if ("error".equals(mUiState)) {
            TextView error = new TextView(requireContext());
            error.setText(mErrorMessage.isEmpty() ? "语音连接失败" : mErrorMessage);
            error.setTextColor(COLOR_RED);
            error.setTextSize(13f);
            error.setGravity(Gravity.CENTER);
            error.setPadding(dp(16), dp(24), dp(16), dp(24));
            LinearLayout.LayoutParams errorParams =
                    new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.WRAP_CONTENT);
            mParticipants.addView(error, errorParams);
            return;
        }
        List<ParticipantUi> participants = displayedParticipants();
        if (participants.isEmpty()) {
            return;
        }
        LayoutInflater inflater = LayoutInflater.from(requireContext());
        for (int i = 0; i < participants.size(); i += 2) {
            LinearLayout row = new LinearLayout(requireContext());
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setLayoutParams(
                    new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.WRAP_CONTENT));

            ParticipantUi first = participants.get(i);
            View firstView = inflater.inflate(R.layout.item_voice_participant, row, false);
            LinearLayout.LayoutParams firstParams =
                    new LinearLayout.LayoutParams(0, dp(111), 1f);
            int margin = dp(5);
            firstParams.setMargins(margin, margin, margin, margin);
            firstView.setLayoutParams(firstParams);
            bindParticipantTile(firstView, first);
            row.addView(firstView);

            if (i + 1 < participants.size()) {
                ParticipantUi second = participants.get(i + 1);
                View secondView = inflater.inflate(R.layout.item_voice_participant, row, false);
                LinearLayout.LayoutParams secondParams =
                        new LinearLayout.LayoutParams(0, dp(111), 1f);
                secondParams.setMargins(margin, margin, margin, margin);
                secondView.setLayoutParams(secondParams);
                bindParticipantTile(secondView, second);
                row.addView(secondView);
            } else {
                Space spacer = new Space(requireContext());
                LinearLayout.LayoutParams spacerParams =
                        new LinearLayout.LayoutParams(0, dp(111), 1f);
                spacerParams.setMargins(margin, margin, margin, margin);
                spacer.setLayoutParams(spacerParams);
                row.addView(spacer);
            }
            mParticipants.addView(row);
        }
        int scrollHeight = mParticipantsScroll.getHeight();
        if (scrollHeight > 0) {
            mParticipants.setMinimumHeight(scrollHeight);
        }
    }

    private void bindParticipantTile(View tile, ParticipantUi p) {
        LinearLayout card = tile.findViewById(R.id.participant_card);
        TextView avatar = tile.findViewById(R.id.participant_avatar);
        TextView name = tile.findViewById(R.id.participant_name);
        TextView meta = tile.findViewById(R.id.participant_meta);
        TextView selfBadge = tile.findViewById(R.id.participant_badge_self);
        FrameLayout statusCircle = tile.findViewById(R.id.participant_status_circle);
        ImageView statusIcon = tile.findViewById(R.id.participant_status_icon);

        boolean reconnecting = "reconnecting".equals(p.connectionState);
        boolean speaking = p.speaking && !p.selfMuted && !p.serverMuted && !p.deafened
                && !reconnecting;
        boolean isSelf = !p.userId.isEmpty() && p.userId.equals(mSelfUserId);

        int cardBackground;
        if (reconnecting) {
            cardBackground = R.drawable.bg_voice_tile_reconnecting;
        } else if (speaking) {
            cardBackground = R.drawable.bg_voice_tile_speaking;
        } else {
            cardBackground = R.drawable.bg_voice_tile;
        }
        card.setBackgroundResource(cardBackground);
        name.setText(p.displayName.isEmpty() ? p.userId : p.displayName);
        selfBadge.setVisibility(isSelf ? View.VISIBLE : View.GONE);

        bindAvatar(avatar, p, speaking, reconnecting);

        statusCircle.setVisibility(View.VISIBLE);
        if (reconnecting) {
            meta.setText("重连中…");
            meta.setTextColor(COLOR_AMBER);
            statusCircle.setBackgroundResource(R.drawable.bg_voice_icon_circle_amber);
            setIcon(statusIcon, R.drawable.ic_voice_wave, COLOR_AMBER);
        } else if (p.serverMuted) {
            meta.setText("已被管理员禁言");
            meta.setTextColor(COLOR_RED);
            statusCircle.setBackgroundResource(R.drawable.bg_voice_icon_circle_red);
            setIcon(statusIcon, R.drawable.ic_lock, COLOR_RED);
        } else if (p.selfMuted) {
            meta.setText("已静音");
            meta.setTextColor(COLOR_RED);
            statusCircle.setBackgroundResource(R.drawable.bg_voice_icon_circle_red);
            setIcon(statusIcon, R.drawable.ic_voice_mic_off, COLOR_RED);
        } else if (p.deafened) {
            meta.setText("已闭麦");
            meta.setTextColor(COLOR_RED);
            statusCircle.setBackgroundResource(R.drawable.bg_voice_icon_circle_red);
            setIcon(statusIcon, R.drawable.ic_voice_headphones, COLOR_RED);
        } else if (speaking) {
            meta.setText("说话中");
            meta.setTextColor(COLOR_GREEN_TEXT);
            statusCircle.setVisibility(View.GONE);
        } else {
            meta.setText("已连接");
            meta.setTextColor(COLOR_MUTED);
            statusCircle.setBackgroundResource(R.drawable.bg_voice_icon_circle);
            setIcon(statusIcon, R.drawable.ic_mic, COLOR_MUTED);
        }

        if (!isSelf && mJoined) {
            tile.setClickable(true);
            tile.setFocusable(true);
            tile.setOnClickListener(v -> showParticipantSheet(p));
            tile.setOnLongClickListener(
                    v -> {
                        showParticipantSheet(p);
                        return true;
                    });
            applySavedVolume(p.userId);
        } else {
            tile.setClickable(false);
            tile.setFocusable(false);
            tile.setOnClickListener(null);
            tile.setOnLongClickListener(null);
        }
    }

    private void setIcon(ImageView view, int resId, int color) {
        view.setImageResource(resId);
        view.setColorFilter(color);
    }

    private void bindAvatar(TextView view, ParticipantUi p, boolean speaking, boolean reconnecting) {
        view.setText(initialOf(p.displayName, p.userId));
        view.setTextColor(Color.WHITE);
        view.setAlpha(reconnecting ? 0.62f : 1f);
        GradientDrawable fallback = avatarGradient(p.userId, speaking);
        view.setBackground(fallback);
        if (TextUtils.isEmpty(p.avatarFileId)) {
            return;
        }
        Bitmap cached = AvatarCache.get(p.avatarFileId);
        if (cached != null) {
            applyAvatarBitmap(view, cached);
            return;
        }
        mAvatarViews
                .computeIfAbsent(p.avatarFileId, key -> new ArrayList<>())
                .add(view);
        String path = mAvatarPaths.get(p.avatarFileId);
        if (path != null) {
            loadAvatarBitmap(p.avatarFileId, path);
        } else {
            requestAvatar(p.avatarFileId);
        }
    }

    private GradientDrawable avatarGradient(String userId, boolean speaking) {
        int idx;
        if (userId != null && !userId.isEmpty() && userId.equals(mSelfUserId)) {
            idx = 0;
        } else {
            idx = (userId == null ? 0 : userId.hashCode()) & 0x7fffffff;
            idx %= AVATAR_GRADIENTS.length;
        }
        GradientDrawable gradient =
                new GradientDrawable(
                        GradientDrawable.Orientation.TL_BR, AVATAR_GRADIENTS[idx]);
        gradient.setShape(GradientDrawable.OVAL);
        if (speaking) {
            gradient.setStroke(dp(3), COLOR_GREEN);
        }
        return gradient;
    }

    private void requestAvatar(String fileId) {
        if (TextUtils.isEmpty(fileId) || mAvatarRequested.contains(fileId)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            return;
        }
        mAvatarRequested.add(fileId);
        long downloadId = runtime.startCachedDownload(fileId, "avatar");
        if (downloadId <= 0) {
            mAvatarRequested.remove(fileId);
            return;
        }
        mAvatarDownloads.put(downloadId, fileId);
    }

    private void loadAvatarBitmap(String fileId, String path) {
        Bitmap cached = AvatarCache.get(fileId);
        if (cached != null) {
            applyAvatarToViews(fileId, cached);
            return;
        }
        if (!mAvatarLoading.add(fileId)) {
            return;
        }
        mImageExecutor.execute(
                () -> {
                    Bitmap bitmap = decodeAvatar(path);
                    mMainHandler.post(
                            () -> {
                                mAvatarLoading.remove(fileId);
                                if (bitmap == null) {
                                    return;
                                }
                                AvatarCache.put(fileId, bitmap);
                                if (isAdded()) {
                                    applyAvatarToViews(fileId, bitmap);
                                }
                            });
                });
    }

    @Nullable
    private static Bitmap decodeAvatar(String path) {
        BitmapFactory.Options bounds = new BitmapFactory.Options();
        bounds.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(path, bounds);
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) {
            return null;
        }
        int sample = 1;
        int target = 128;
        while (bounds.outWidth / sample > target || bounds.outHeight / sample > target) {
            sample *= 2;
        }
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inSampleSize = sample;
        return BitmapFactory.decodeFile(path, options);
    }

    private void applyAvatarToViews(String fileId, Bitmap bitmap) {
        if (!isAdded() || getContext() == null) {
            return;
        }
        List<TextView> views = mAvatarViews.get(fileId);
        if (views == null) {
            return;
        }
        for (TextView view : views) {
            if (view.getParent() != null) {
                applyAvatarBitmap(view, bitmap);
            }
        }
    }

    private void applyAvatarBitmap(TextView view, Bitmap bitmap) {
        RoundedBitmapDrawable drawable =
                RoundedBitmapDrawableFactory.create(getResources(), bitmap);
        drawable.setCircular(true);
        view.setBackground(drawable);
        view.setText("");
        view.setAlpha(1f);
    }

    private void handleDownloadCompleted(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            long downloadId = (long) root.optDouble("download_id", 0);
            String fileId = mAvatarDownloads.remove(downloadId);
            if (fileId == null) {
                return;
            }
            JSONObject file = root.optJSONObject("file");
            String path = file == null ? "" : file.optString("local_path", "");
            if (path.isEmpty()) {
                mAvatarRequested.remove(fileId);
                return;
            }
            mAvatarPaths.put(fileId, path);
            loadAvatarBitmap(fileId, path);
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad download.completed payload");
        }
    }

    private void handleDownloadFailed(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            long downloadId = (long) root.optDouble("download_id", 0);
            String fileId = mAvatarDownloads.remove(downloadId);
            if (fileId != null) {
                mAvatarRequested.remove(fileId);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.voice] bad download.failed payload");
        }
    }

    private void applySavedVolume(String userId) {
        if (userId.isEmpty() || mAppliedVolumeUsers.contains(userId)) {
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

    private void showParticipantSheet(ParticipantUi participant) {
        if (!isAdded() || getContext() == null) {
            return;
        }
        Dialog dialog = new Dialog(requireContext());
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setContentView(R.layout.dialog_voice_participant);
        TextView avatar = dialog.findViewById(R.id.sheet_avatar);
        TextView name = dialog.findViewById(R.id.sheet_name);
        SeekBar volume = dialog.findViewById(R.id.sheet_volume);
        TextView volumeValue = dialog.findViewById(R.id.sheet_volume_value);
        LinearLayout adminMute = dialog.findViewById(R.id.sheet_admin_mute);
        ImageView adminIcon = dialog.findViewById(R.id.sheet_admin_icon);
        TextView adminLabel = dialog.findViewById(R.id.sheet_admin_label);
        View cancel = dialog.findViewById(R.id.sheet_cancel);

        name.setText(participant.displayName.isEmpty()
                ? participant.userId : participant.displayName);
        bindSheetAvatar(avatar, participant);

        SharedPreferences prefs =
                requireContext().getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        int initialProgress = Math.round(prefs.getFloat(participant.userId, 1.0f) * 100f);
        volume.setProgress(initialProgress);
        volumeValue.setText(initialProgress + "%");
        volume.setOnSeekBarChangeListener(
                new SeekBar.OnSeekBarChangeListener() {
                    @Override
                    public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                        volumeValue.setText(progress + "%");
                        if (!fromUser) {
                            return;
                        }
                        float value = progress / 100f;
                        prefs.edit().putFloat(participant.userId, value).apply();
                        VeloRuntime runtime = runtime();
                        if (runtime != null) {
                            runtime.setParticipantVolume(participant.userId, value);
                        }
                    }

                    @Override
                    public void onStartTrackingTouch(SeekBar seekBar) {}

                    @Override
                    public void onStopTrackingTouch(SeekBar seekBar) {}
                });

        if (mSelfCanManage) {
            adminMute.setVisibility(View.VISIBLE);
            setIcon(adminIcon, R.drawable.ic_voice_mic_off, COLOR_RED);
            adminLabel.setText(participant.serverMuted ? "解除禁言" : "管理员禁言");
            adminMute.setOnClickListener(
                    v -> {
                        VeloRuntime runtime = runtime();
                        if (runtime != null) {
                            runtime.serverMuteVoice(
                                    participant.userId, !participant.serverMuted);
                        }
                        dialog.dismiss();
                    });
        } else {
            adminMute.setVisibility(View.GONE);
        }
        cancel.setOnClickListener(v -> dialog.dismiss());
        dialog.show();
        Window window = dialog.getWindow();
        if (window != null) {
            window.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            window.setLayout(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT);
            window.setGravity(Gravity.BOTTOM);
            window.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
            WindowManager.LayoutParams params = window.getAttributes();
            params.dimAmount = 0.35f;
            window.setAttributes(params);
        }
    }

    private void bindSheetAvatar(TextView view, ParticipantUi participant) {
        view.setText(initialOf(participant.displayName, participant.userId));
        view.setTextColor(Color.WHITE);
        view.setBackground(avatarGradient(participant.userId, false));
        if (TextUtils.isEmpty(participant.avatarFileId)) {
            return;
        }
        Bitmap cached = AvatarCache.get(participant.avatarFileId);
        if (cached != null) {
            applyAvatarBitmap(view, cached);
        } else {
            requestAvatar(participant.avatarFileId);
        }
    }

    private static String initialOf(String name, String fallback) {
        String text = name == null ? "" : name.trim();
        if (text.isEmpty()) {
            text = fallback == null ? "" : fallback.trim();
        }
        if (text.isEmpty()) {
            return "?";
        }
        return text.substring(0, 1).toUpperCase(Locale.ROOT);
    }

    private void updateControls() {
        mJoinDock.setVisibility(mJoined ? View.GONE : View.VISIBLE);
        mControlDock.setVisibility(mJoined ? View.VISIBLE : View.GONE);
        if (mConnecting) {
            mJoin.setText("正在连接语音…");
            mJoin.setEnabled(false);
            mJoin.setAlpha(0.72f);
        } else {
            mJoin.setText("加入语音");
            mJoin.setEnabled(true);
            mJoin.setAlpha(1f);
        }

        if (mMuted) {
            mMuteCircle.setBackgroundResource(R.drawable.bg_voice_control_leave);
            setIcon(mMuteIcon, R.drawable.ic_voice_mic_off, COLOR_RED);
            mMute.setText("取消静音");
        } else {
            mMuteCircle.setBackgroundResource(R.drawable.bg_voice_control_primary);
            setIcon(mMuteIcon, R.drawable.ic_mic, Color.WHITE);
            mMute.setText("静音");
        }
        if (mDeafened) {
            mDeafenCircle.setBackgroundResource(R.drawable.bg_voice_control_primary);
            setIcon(mDeafenIcon, R.drawable.ic_voice_headphones, Color.WHITE);
            mDeafen.setText("取消闭麦");
        } else {
            mDeafenCircle.setBackgroundResource(R.drawable.bg_voice_control_normal);
            setIcon(mDeafenIcon, R.drawable.ic_voice_headphones, COLOR_PRIMARY);
            mDeafen.setText("闭麦");
        }
        mRouteCircle.setBackgroundResource(R.drawable.bg_voice_control_normal);
        setIcon(mRouteIcon, R.drawable.ic_voice_speaker, COLOR_PRIMARY);
        refreshRouteLabel();
        mLeaveCircle.setBackgroundResource(R.drawable.bg_voice_control_leave);
        setIcon(mLeaveIcon, R.drawable.ic_voice_hangup, COLOR_RED);
        mLeave.setText("离开");
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private static final class ParticipantUi {
        String userId = "";
        String displayName = "";
        String avatarFileId = "";
        boolean selfMuted;
        boolean serverMuted;
        boolean deafened;
        boolean speaking;
        String connectionState = "connected";

        static ParticipantUi from(JSONObject source) {
            ParticipantUi p = new ParticipantUi();
            p.userId = source.optString("user_id", "");
            p.displayName = source.optString("display_name", p.userId);
            p.avatarFileId = source.optString("avatar_file_id", "");
            p.selfMuted = source.optBoolean("self_muted", false);
            p.serverMuted = source.optBoolean("server_muted", false);
            p.deafened = source.optBoolean("deafened", false);
            p.speaking = source.optBoolean("speaking", false);
            String conn = source.optString("connection_state", "connected");
            p.connectionState = conn.isEmpty() ? "connected" : conn;
            return p;
        }
    }
}
