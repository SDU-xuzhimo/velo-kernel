// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.app.AlertDialog;
import android.content.Context;
import android.os.Bundle;
import android.os.SystemClock;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.text.Editable;
import android.text.InputFilter;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.graphics.drawable.RoundedBitmapDrawable;
import androidx.core.graphics.drawable.RoundedBitmapDrawableFactory;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.NewPageActivity;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** 频道列表。数据来自 Runtime 的 room.state / room.channels 事件。 */
public class ChannelListFragment extends BaseFragment {
    private static final String TAG = "Velo";
    private static final long OPEN_CHANNEL_DEBOUNCE_MS = 600;

    private final List<Channel> mChannels = new ArrayList<>();

    private TextView mRoomName;
    private TextView mRoomSubtitle;
    private TextView mAvatar;
    private EditText mSearch;
    private LinearLayout mVoiceContainer;
    private LinearLayout mTextContainer;
    private TextView mEmpty;

    private String mFilter = "";
    private String mAvatarFileId = "";
    private String mLoadedAvatarFileId = "";
    private long mLastOpenChannelAt;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_channel_list;
    }

    @Override
    protected void initView(@NonNull View root) {
        mRoomName = root.findViewById(R.id.channel_room_name);
        mRoomSubtitle = root.findViewById(R.id.channel_room_subtitle);
        mAvatar = root.findViewById(R.id.channel_avatar);
        mSearch = root.findViewById(R.id.channel_search);
        mVoiceContainer = root.findViewById(R.id.voice_channel_container);
        mTextContainer = root.findViewById(R.id.text_channel_container);
        mEmpty = root.findViewById(R.id.channel_empty);

        mAvatar.setOnClickListener(
                v -> {
                    if (getParentFragment() instanceof HomeFragment) {
                        ((HomeFragment) getParentFragment()).selectProfile();
                    }
                });
        root.findViewById(R.id.channel_add_top).setOnClickListener(v -> showCreateChannelDialog());
        root.findViewById(R.id.channel_add_voice)
                .setOnClickListener(v -> showCreateChannelDialog("voice"));
        root.findViewById(R.id.channel_add_text)
                .setOnClickListener(v -> showCreateChannelDialog("text"));
        root.findViewById(R.id.channel_create)
                .setOnClickListener(v -> showCreateChannelDialog());

        mSearch.addTextChangedListener(
                new TextWatcher() {
                    @Override
                    public void beforeTextChanged(
                            CharSequence s, int start, int count, int after) {}

                    @Override
                    public void onTextChanged(CharSequence s, int start, int before, int count) {}

                    @Override
                    public void afterTextChanged(Editable s) {
                        mFilter = s == null ? "" : s.toString().trim().toLowerCase(Locale.ROOT);
                        renderChannels();
                    }
                });

        applyUser(app().getLastAuthUserJson());
        applyRoomState(app().getLastRoomStateJson());
        String channels = app().getLastRoomChannelsJson();
        if (!channels.isEmpty()) {
            applyChannelsPayload(channels);
        } else {
            renderChannels();
        }
    }

    @Override
    public void onStart() {
        super.onStart();
        // 从频道页返回后允许立即再次进入，避免防抖误伤正常操作。
        mLastOpenChannelAt = 0;
        applyUser(app().getLastAuthUserJson());
        applyRoomState(app().getLastRoomStateJson());
        applyChannelsPayload(app().getLastRoomChannelsJson());
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
            case "room.state":
                applyRoomState(payload);
                break;
            case "room.channels":
                applyChannelsPayload(payload);
                break;
            case "room.channel.created":
                toast("频道已创建");
                break;
            case "chat.error":
                handleChannelError(payload);
                break;
            case "auth.user":
                applyUser(payload);
                break;
            case "download.completed":
                handleAvatarDownload(payload);
                break;
            default:
                break;
        }
    }

    private void applyRoomState(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            String roomName = root.optString("room_name", "");
            if (!roomName.isEmpty()) {
                mRoomName.setText(roomName);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad room.state payload");
        }
        updateSubtitle();
    }

    private void applyChannelsPayload(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        mChannels.clear();
        try {
            JSONArray array = new JSONObject(payload).optJSONArray("channels");
            if (array != null) {
                for (int i = 0; i < array.length(); i++) {
                    JSONObject source = array.optJSONObject(i);
                    if (source == null) {
                        continue;
                    }
                    Channel channel = new Channel(source);
                    if (!channel.id.isEmpty()) {
                        mChannels.add(channel);
                    }
                }
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad room.channels payload");
        }
        renderChannels();
    }

    private void renderChannels() {
        if (mVoiceContainer == null || mTextContainer == null) {
            return;
        }
        mVoiceContainer.removeAllViews();
        mTextContainer.removeAllViews();

        LayoutInflater inflater = LayoutInflater.from(requireContext());
        int voiceCount = 0;
        int textCount = 0;
        boolean firstVoice = true;

        for (Channel channel : mChannels) {
            if (!matchesFilter(channel)) {
                continue;
            }
            if (channel.voice) {
                if (firstVoice) {
                    mVoiceContainer.addView(buildFeaturedVoice(inflater, channel));
                    firstVoice = false;
                } else {
                    mVoiceContainer.addView(buildVoice(inflater, channel));
                }
                voiceCount++;
            } else {
                mTextContainer.addView(buildText(inflater, channel));
                textCount++;
            }
        }

        if (voiceCount == 0) {
            mVoiceContainer.addView(buildPlaceholder("暂无语音频道"));
        }
        if (textCount == 0) {
            mTextContainer.addView(buildPlaceholder("暂无文字频道"));
        }
        boolean empty = mChannels.isEmpty();
        mEmpty.setVisibility(empty ? View.VISIBLE : View.GONE);
        updateSubtitle();
    }

    private boolean matchesFilter(Channel channel) {
        return mFilter.isEmpty() || channel.name.toLowerCase(Locale.ROOT).contains(mFilter);
    }

    private View buildFeaturedVoice(LayoutInflater inflater, Channel channel) {
        View item =
                inflater.inflate(
                        R.layout.item_voice_channel_featured, mVoiceContainer, false);
        TextView title = item.findViewById(R.id.voice_featured_title);
        TextView subtitle = item.findViewById(R.id.voice_featured_subtitle);
        TextView join = item.findViewById(R.id.voice_featured_join);
        title.setText(channel.name);
        subtitle.setText(
                channel.voiceJoined && !channel.voiceJoinedOnThisDevice
                        ? "已在 " + (channel.voiceDeviceName.isEmpty()
                                ? "其他设备" : channel.voiceDeviceName) + " 加入"
                        : channel.memberCount > 0
                                ? channel.memberCount + " 人在麦 · 随时进来聊两句"
                                : "空闲 · 随时进来聊两句");
        join.setText("加入");
        item.setOnClickListener(v -> openVoiceChannel(channel));
        return item;
    }

    private View buildVoice(LayoutInflater inflater, Channel channel) {
        View item = inflater.inflate(R.layout.item_voice_channel, mVoiceContainer, false);
        TextView title = item.findViewById(R.id.voice_channel_title);
        TextView subtitle = item.findViewById(R.id.voice_channel_subtitle);
        TextView action = item.findViewById(R.id.voice_channel_action);
        title.setText(channel.name);
        subtitle.setText(
                channel.voiceJoined && !channel.voiceJoinedOnThisDevice
                        ? "已在 " + (channel.voiceDeviceName.isEmpty()
                                ? "其他设备" : channel.voiceDeviceName) + " 加入"
                        : channel.memberCount > 0
                                ? channel.memberCount + " 人在麦"
                                : "空闲 · 点击开始语音");
        action.setText(channel.memberCount > 0 ? "进入" : "开始");
        item.setOnClickListener(v -> openVoiceChannel(channel));
        return item;
    }

    private View buildText(LayoutInflater inflater, Channel channel) {
        View item = inflater.inflate(R.layout.item_text_channel, mTextContainer, false);
        TextView title = item.findViewById(R.id.text_channel_title);
        TextView subtitle = item.findViewById(R.id.text_channel_subtitle);
        TextView badge = item.findViewById(R.id.text_channel_badge);
        title.setText(channel.name);
        if (!channel.lastMessagePreview.isEmpty()) {
            String sender = channel.lastMessageSender.isEmpty()
                    ? "新消息"
                    : channel.lastMessageSender;
            subtitle.setText(sender + "：" + channel.lastMessagePreview);
        } else {
            subtitle.setText("文字频道");
        }
        if (channel.unreadCount > 0) {
            badge.setVisibility(View.VISIBLE);
            badge.setText(channel.unreadCount > 99
                    ? "99+"
                    : String.valueOf(channel.unreadCount));
        } else {
            badge.setVisibility(View.GONE);
        }
        item.setOnClickListener(v -> openTextChannel(channel));
        return item;
    }

    private View buildPlaceholder(String text) {
        TextView view = new TextView(requireContext());
        view.setText(text);
        view.setTextColor(requireContext().getColor(R.color.sk_muted));
        view.setTextSize(11);
        view.setGravity(Gravity.CENTER);
        view.setPadding(0, dp(14), 0, dp(14));
        view.setLayoutParams(
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));
        return view;
    }

    private void updateSubtitle() {
        if (mRoomSubtitle == null) {
            return;
        }
        int voices = 0;
        for (Channel channel : mChannels) {
            if (channel.voice) {
                voices++;
            }
        }
        if (mChannels.isEmpty()) {
            mRoomSubtitle.setText("正在同步频道…");
        } else {
            mRoomSubtitle.setText(
                    mChannels.size()
                            + " 个频道"
                            + (voices > 0 ? " · " + voices + " 个语音" : ""));
        }
    }

    private void applyUser(@Nullable String payload) {
        String name = "";
        String avatarFileId = "";
        if (payload != null && !payload.isEmpty()) {
            try {
                JSONObject user = new JSONObject(payload);
                name = user.optString("display_name", "");
                if (name.isEmpty()) {
                    name = user.optString("username", "");
                }
                avatarFileId = user.optString("avatar_file_id", "");
            } catch (JSONException e) {
                VeloLog.w(TAG, "[velo.ui] bad auth.user payload");
            }
        }
        if (mAvatar == null) {
            return;
        }
        boolean changed = !avatarFileId.equals(mAvatarFileId);
        mAvatarFileId = avatarFileId;
        if (avatarFileId.isEmpty()) {
            showInitialAvatar(name);
        } else if (changed) {
            loadAvatar(avatarFileId);
        }
    }

    private void loadAvatar(String fileId) {
        if (fileId.isEmpty() || fileId.equals(mLoadedAvatarFileId)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            runWhenRuntimeReady(() -> loadAvatar(fileId));
            return;
        }
        mLoadedAvatarFileId = fileId;
        runtime.startCachedDownload(fileId, "avatar");
    }

    private void handleAvatarDownload(@Nullable String payload) {
        if (payload == null || !isAdded() || getContext() == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            JSONObject file = root.optJSONObject("file");
            if (file == null || !"avatar".equals(file.optString("variant", ""))) {
                return;
            }
            if (!mAvatarFileId.equals(file.optString("id", ""))) {
                return;
            }
            String path = file.optString("local_path", "");
            if (path.isEmpty()) {
                return;
            }
            Bitmap bitmap = BitmapFactory.decodeFile(path);
            if (bitmap == null) {
                return;
            }
            RoundedBitmapDrawable drawable =
                    RoundedBitmapDrawableFactory.create(getResources(), bitmap);
            drawable.setCircular(true);
            mAvatar.setText("");
            mAvatar.setBackground(drawable);
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad download.completed payload");
        }
    }

    private void showInitialAvatar(String name) {
        mAvatar.setBackgroundResource(R.drawable.bg_avatar);
        mAvatar.setText(initialOf(name));
    }

    private static String initialOf(String name) {
        if (name == null || name.trim().isEmpty()) {
            return "K";
        }
        return name.trim().substring(0, 1).toUpperCase(Locale.ROOT);
    }

    private void openVoiceChannel(Channel channel) {
        long now = SystemClock.elapsedRealtime();
        if (now - mLastOpenChannelAt < OPEN_CHANNEL_DEBOUNCE_MS) {
            return;
        }
        mLastOpenChannelAt = now;
        Bundle args = new Bundle();
        args.putString(VoiceChannelFragment.ARG_CHANNEL_ID, channel.id);
        args.putString(VoiceChannelFragment.ARG_CHANNEL_NAME, channel.name);
        NewPageActivity.start(requireActivity(), VoiceChannelFragment.class, args);
    }

    private void openTextChannel(Channel channel) {
        long now = SystemClock.elapsedRealtime();
        if (now - mLastOpenChannelAt < OPEN_CHANNEL_DEBOUNCE_MS) {
            return;
        }
        mLastOpenChannelAt = now;
        Bundle args = new Bundle();
        args.putString(TextChannelFragment.ARG_CHANNEL_ID, channel.id);
        args.putString(TextChannelFragment.ARG_CHANNEL_NAME, channel.name);
        NewPageActivity.start(requireActivity(), TextChannelFragment.class, args);
    }

    private void showCreateChannelDialog() {
        showCreateChannelDialog("text");
    }

    private void showCreateChannelDialog(String defaultKind) {
        Context context = requireContext();
        LinearLayout form = new LinearLayout(context);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText nameInput = new EditText(context);
        nameInput.setHint("频道名称");
        nameInput.setSingleLine(true);
        nameInput.setFilters(new InputFilter[] {new InputFilter.LengthFilter(30)});
        form.addView(
                nameInput,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));

        RadioGroup group = new RadioGroup(context);
        group.setOrientation(RadioGroup.HORIZONTAL);
        group.setPadding(0, dp(8), 0, 0);
        RadioButton textButton = new RadioButton(context);
        textButton.setId(View.generateViewId());
        textButton.setText("文字频道");
        RadioButton voiceButton = new RadioButton(context);
        voiceButton.setId(View.generateViewId());
        voiceButton.setText("语音频道");
        group.addView(textButton);
        group.addView(voiceButton);
        group.check("voice".equals(defaultKind) ? voiceButton.getId() : textButton.getId());
        form.addView(group);

        AlertDialog dialog =
                new AlertDialog.Builder(context)
                        .setTitle("创建频道")
                        .setView(form)
                        .setPositiveButton("创建", null)
                        .setNegativeButton("取消", null)
                        .create();
        dialog.setOnShowListener(
                ignored ->
                        dialog.getButton(AlertDialog.BUTTON_POSITIVE)
                                .setOnClickListener(
                                        v -> {
                                            String name = nameInput.getText().toString().trim();
                                            if (TextUtils.isEmpty(name)) {
                                                toast("请输入频道名称");
                                                return;
                                            }
                                            String kind =
                                                    group.getCheckedRadioButtonId()
                                                                    == voiceButton.getId()
                                                            ? "voice"
                                                            : "text";
                                            VeloRuntime runtime = runtime();
                                            if (runtime == null) {
                                                toast("正在启动，请稍候");
                                                return;
                                            }
                                            runtime.createChannel(name, kind);
                                            dialog.dismiss();
                                        }));
        dialog.show();
    }

    private void handleChannelError(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            String requestType = root.optString("request_type", "");
            if (!requestType.isEmpty() && !"channel.create".equals(requestType)) {
                return;
            }
            String code = root.optString("code", "unknown");
            String serverMessage = root.optString("message", "");
            VeloLog.w(
                    TAG,
                    "[velo.ui] channel.create failed code="
                            + code
                            + " message="
                            + serverMessage);
            String message;
            switch (code) {
                case "channel_exists":
                    message = "已存在同名频道，请换一个名称";
                    break;
                case "invalid_channel_name":
                    message = "频道名称需为 1–30 个字符";
                    break;
                case "invalid_channel_kind":
                    message = "不支持的频道类型";
                    break;
                case "invalid_room":
                    message = "当前不在房间中";
                    break;
                default:
                    message = "创建频道失败，请稍后重试";
                    break;
            }
            toast(message);
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad chat.error payload");
        }
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }

    private static final class Channel {
        final String id;
        final String name;
        final boolean voice;
        final int memberCount;
        final boolean voiceJoined;
        final boolean voiceJoinedOnThisDevice;
        final String voiceDeviceName;
        final int unreadCount;
        final String lastMessagePreview;
        final String lastMessageSender;

        Channel(JSONObject source) {
            id = source.optString("id", "");
            name = source.optString("name", id);
            voice = "voice".equals(source.optString("kind", "text"));
            memberCount = source.optInt("member_count", 0);
            JSONObject voiceState = source.optJSONObject("voice");
            voiceJoined = voiceState != null && voiceState.optBoolean("joined", false);
            voiceJoinedOnThisDevice =
                    voiceState != null && voiceState.optBoolean("joined_on_this_device", false);
            voiceDeviceName =
                    voiceState == null ? "" : voiceState.optString("device_name", "");
            unreadCount = source.optInt("unread_count", 0);
            JSONObject lastMessage = source.optJSONObject("last_message");
            lastMessagePreview =
                    lastMessage == null
                            ? ""
                            : lastMessage.optString("preview", "");
            lastMessageSender =
                    lastMessage == null
                            ? ""
                            : lastMessage.optString("sender_name", "");
        }
    }
}
