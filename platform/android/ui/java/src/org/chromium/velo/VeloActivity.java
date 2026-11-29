// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import org.chromium.content_public.browser.WebContents;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Velo 主界面。
 *
 * <p>底部只有「房间 / 我的」两个 Tab。房间 Tab 直接进入默认房间「爽K大家庭」，
 * 展示可折叠的频道分组；文字频道进入聊天界面，语音频道暂为占位。
 */
@JNINamespace("velo")
public class VeloActivity extends Activity implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";

    // 调试用：adb start 传入，触发认证/聊天流程。
    private static final String EXTRA_AUTH_MODE = "velo_auth_mode";
    private static final String EXTRA_AUTH_USERNAME = "velo_auth_username";
    private static final String EXTRA_AUTH_PASSWORD = "velo_auth_password";
    private static final String EXTRA_AUTH_URL = "velo_auth_url";
    private static final String EXTRA_AUTH_SESSION_ID = "velo_auth_session_id";
    private static final String EXTRA_AUTH_OLD_PASSWORD = "velo_auth_old_password";
    private static final String EXTRA_AUTH_NEW_PASSWORD = "velo_auth_new_password";
    private static final String EXTRA_CHAT_BODY = "velo_chat_body";
    private static final String EXTRA_CHANNEL_ID = "velo_channel_id";
    private static final String EXTRA_CHANNEL_NAME = "velo_channel_name";
    private static final String EXTRA_CHANNEL_KIND = "velo_channel_kind";
    private static final String EXTRA_MESSAGE_ID = "velo_message_id";
    private static final String EXTRA_UPLOAD_PATH = "velo_upload_path";
    private static final String EXTRA_UPLOAD_NAME = "velo_upload_name";
    private static final String EXTRA_UPLOAD_MIME = "velo_upload_mime";
    private static final String EXTRA_UPLOAD_SHA256 = "velo_upload_sha256";
    private static final String EXTRA_UPLOAD_SIZE = "velo_upload_size";
    private static final String EXTRA_UPLOAD_URI = "velo_upload_uri";
    private static final String EXTRA_DOWNLOAD_FILE_ID = "velo_download_file_id";
    private static final String EXTRA_DOWNLOAD_URL = "velo_download_url";
    private static final String EXTRA_DOWNLOAD_NAME = "velo_download_name";
    private static final String EXTRA_DOWNLOAD_MIME = "velo_download_mime";
    private static final String EXTRA_DOWNLOAD_KIND = "velo_download_kind";
    private static final String EXTRA_DOWNLOAD_SHA256 = "velo_download_sha256";
    private static final String EXTRA_DOWNLOAD_SIZE = "velo_download_size";
    private static final String EXTRA_DOWNLOAD_PATH = "velo_download_path";
    private static final String EXTRA_DOWNLOAD_CACHE = "velo_download_cache";
    private static final String EXTRA_DOWNLOAD_VARIANT = "velo_download_variant";
    private static final String EXTRA_DOWNLOAD_ID = "velo_download_id";
    private static final String EXTRA_UPLOAD_ID = "velo_upload_id";

    private static final int TAB_ROOM = 0;
    private static final int TAB_PROFILE = 1;
    private static final String DEFAULT_ROOM_NAME = "爽K大家庭";
    private static final String DEFAULT_TEXT_CHANNEL_ID = "channel-general";

    private VeloRuntime mRuntime;
    private Runnable mRuntimeReadyCallback;

    private FrameLayout mRootContainer;
    private LinearLayout mMainView;
    private ScrollView mAuthView;

    // 登录/注册表单。
    private TextView mAuthTitleView;
    private TextView mAuthStatusView;
    private TextView mAuthErrorView;
    private ProgressBar mAuthProgress;
    private EditText mUsernameInput;
    private EditText mPasswordInput;
    private Button mAuthPrimaryButton;
    private Button mAuthSwitchButton;
    private Button mAuthRetryButton;
    private AlertDialog mForcedPasswordDialog;

    // 主界面 Tab。
    private FrameLayout mTabContent;
    private View mRoomView;
    private View mProfileView;
    private TextView[] mTabButtons;

    // 房间 / 频道。
    private View mChannelListView;
    private View mChatView;
    private LinearLayout mChannelGroupsContainer;
    private TextView mRoomTitleView;
    private final List<ChannelGroup> mChannelGroups = new ArrayList<>();
    private final Map<String, Boolean> mGroupExpanded = new LinkedHashMap<>();
    private Channel mCurrentChannel;
    private TextView mChatTitle;
    private TextView mChatSubtitle;
    private ScrollView mMessageScroll;
    private LinearLayout mMessageList;
    private EditText mChatInput;
    private Button mChatSendButton;
    private boolean mSignalingReady;
    private boolean mRoomJoined;
    private String mCurrentUserId = "";
    private String mPendingOpenChannelId;
    private final Map<String, Map<String, JSONObject>> mMessagesByChannel =
            new LinkedHashMap<>();
    private final Map<String, MessageActionProvider> mMessageActionProviders =
            new HashMap<>();

    // 我的页。
    private TextView mProfileNameView;
    private TextView mProfileSubtitleView;
    private LinearLayout mSessionsContainer;

    private boolean mAuthDebugCommandRan;

    private static final class Channel {
        final String id;
        final String name;
        final String kind;
        final boolean voice;
        final int capacity;
        final int memberCount;
        final boolean joined;
        final JSONObject permissions;

        Channel(JSONObject source) {
            id = source.optString("id", "");
            name = source.optString("name", id);
            kind = source.optString("kind", "text");
            voice = "voice".equals(kind);
            capacity = source.optInt("capacity", 20);
            memberCount = source.optInt("member_count", 0);
            joined = source.optBoolean("joined", false);
            permissions = source.optJSONObject("permissions");
        }

        boolean canSendText() {
            return permissions != null && permissions.optBoolean("can_send_text", false);
        }

        boolean canJoinVoice() {
            return permissions != null && permissions.optBoolean("can_join_voice", false);
        }
    }

    private static final class ChannelGroup {
        final String name;
        final boolean voiceGroup;
        final List<Channel> channels = new ArrayList<>();

        ChannelGroup(String name, boolean voiceGroup) {
            this.name = name;
            this.voiceGroup = voiceGroup;
        }
    }

    private interface MessageActionProvider {
        void addActions(List<MessageAction> actions, JSONObject message);
    }

    private static final class MessageAction {
        final String label;
        final Runnable action;

        MessageAction(String label, Runnable action) {
            this.label = label;
            this.action = action;
        }
    }

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        VeloLog.i(TAG, "[velo.chromium] VeloActivity.onCreate");

        registerMessageActionProviders();
        buildRootUi();
        configureSystemBars();
        applyWindowInsets(mRootContainer);

        // Runtime 由 Application 持有；Activity 重建不影响登录态。
        VeloApplication app = (VeloApplication) getApplication();
        mRuntimeReadyCallback = this::onRuntimeReady;
        app.addEventListener(this);
        app.addRuntimeReadyCallback(mRuntimeReadyCallback);
    }

    private void onRuntimeReady() {
        VeloApplication app = (VeloApplication) getApplication();
        mRuntime = app.getRuntime();
        if (mRuntime == null) {
            VeloLog.e(TAG, "[velo.chromium] runtime ready without runtime");
            return;
        }
        VeloLog.i(TAG, "[velo.chromium] runtime ready; state=" + mRuntime.getState());
        mRuntime.onAppForeground();

        String statePayload = app.getLastAuthStatePayload();
        if (statePayload == null || statePayload.isEmpty()) {
            statePayload = "{\"state\":\"" + mRuntime.getAuthState() + "\"}";
        }
        applyAuthStatePayload(statePayload);
        applyAuthUserPayload(app.getLastAuthUserJson());
        String channelsPayload = app.getLastRoomChannelsJson();
        if (channelsPayload != null && !channelsPayload.isEmpty()) {
            applyChannelsPayload(channelsPayload);
        }
        String openedChannelPayload = app.getLastOpenedChannelJson();
        if (openedChannelPayload != null && !openedChannelPayload.isEmpty()) {
            try {
                JSONObject channel = new JSONObject(openedChannelPayload)
                        .optJSONObject("channel");
                if (channel != null) {
                    requestOpenChannel(channel.optString("id", ""));
                }
            } catch (JSONException e) {
                VeloLog.w(TAG, "[velo.chat] bad cached channel payload");
            }
        }

        maybeRunAuthDebugCommand(app, /*force=*/false);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        mAuthDebugCommandRan = false;
        maybeRunAuthDebugCommand((VeloApplication) getApplication(), /*force=*/true);
    }

    // ---------------------------------------------------------------------
    // 根视图 / 登录门禁
    // ---------------------------------------------------------------------

    private void buildRootUi() {
        mRootContainer = new FrameLayout(this);
        mMainView = buildMainView();
        mMainView.setVisibility(View.GONE);
        mAuthView = buildAuthView();

        mRootContainer.addView(mMainView, matchParent());
        mRootContainer.addView(mAuthView, matchParent());
        setContentView(mRootContainer);

        applyAuthStatePayload("");
    }

    private ScrollView buildAuthView() {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);

        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setGravity(Gravity.CENTER_HORIZONTAL);
        form.setPadding(dp(24), dp(56), dp(24), dp(24));

        TextView brand = new TextView(this);
        brand.setText("Velo");
        brand.setTextSize(34);
        brand.setTypeface(Typeface.DEFAULT_BOLD);
        brand.setGravity(Gravity.CENTER);
        form.addView(brand, matchWidthWrap());

        mAuthTitleView = new TextView(this);
        mAuthTitleView.setText("登录 Velo");
        mAuthTitleView.setTextSize(18);
        mAuthTitleView.setGravity(Gravity.CENTER);
        mAuthTitleView.setPadding(0, dp(12), 0, dp(24));
        form.addView(mAuthTitleView, matchWidthWrap());

        mUsernameInput = new EditText(this);
        mUsernameInput.setHint("用户名");
        mUsernameInput.setSingleLine(true);
        mUsernameInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        form.addView(mUsernameInput, matchWidthWrap());

        mPasswordInput = new EditText(this);
        mPasswordInput.setHint("密码");
        mPasswordInput.setSingleLine(true);
        mPasswordInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        mPasswordInput.setImeOptions(EditorInfo.IME_ACTION_DONE);
        mPasswordInput.setOnEditorActionListener(
                (v, actionId, event) -> {
                    if (actionId == EditorInfo.IME_ACTION_DONE
                            || actionId == EditorInfo.IME_ACTION_GO) {
                        submitAuth();
                        return true;
                    }
                    return false;
                });
        form.addView(mPasswordInput, matchWidthWrap());

        mAuthPrimaryButton = new Button(this);
        mAuthPrimaryButton.setText("登录");
        mAuthPrimaryButton.setOnClickListener(v -> submitAuth());
        form.addView(mAuthPrimaryButton, matchWidthWrapWithTop(dp(16)));

        mAuthSwitchButton = new Button(this);
        mAuthSwitchButton.setText("账号由管理员发放");
        mAuthSwitchButton.setOnClickListener(v -> toast("请联系管理员获取账号"));
        form.addView(mAuthSwitchButton, matchWidthWrap());

        mAuthRetryButton = new Button(this);
        mAuthRetryButton.setText("重试恢复登录");
        mAuthRetryButton.setVisibility(View.GONE);
        mAuthRetryButton.setOnClickListener(
                v -> {
                    if (mRuntime != null) {
                        mRuntime.restoreSession();
                    }
                });
        form.addView(mAuthRetryButton, matchWidthWrap());

        mAuthProgress = new ProgressBar(this);
        mAuthProgress.setIndeterminate(true);
        mAuthProgress.setVisibility(View.GONE);
        form.addView(mAuthProgress, wrapWithTop(dp(16)));

        mAuthStatusView = new TextView(this);
        mAuthStatusView.setTextSize(14);
        mAuthStatusView.setGravity(Gravity.CENTER);
        mAuthStatusView.setVisibility(View.GONE);
        form.addView(mAuthStatusView, matchWidthWrap());

        mAuthErrorView = new TextView(this);
        mAuthErrorView.setTextSize(14);
        mAuthErrorView.setTextColor(0xFFB00020);
        mAuthErrorView.setGravity(Gravity.CENTER);
        mAuthErrorView.setVisibility(View.GONE);
        form.addView(mAuthErrorView, matchWidthWrap());

        scroll.addView(form, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return scroll;
    }

    private LinearLayout buildMainView() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xFFF5F5F5);

        mTabContent = new FrameLayout(this);
        mRoomView = buildRoomView();
        mProfileView = buildProfileView();

        mTabContent.addView(mRoomView, matchParent());
        mTabContent.addView(mProfileView, matchParent());

        root.addView(
                mTabContent,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, 0, /* weight= */ 1f));
        root.addView(
                buildTabBar(),
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));

        selectTab(TAB_ROOM);
        return root;
    }

    private LinearLayout buildTabBar() {
        LinearLayout tabBar = new LinearLayout(this);
        tabBar.setOrientation(LinearLayout.HORIZONTAL);
        tabBar.setBackgroundColor(0xFFFFFFFF);

        final String[] labels = {"房间", "我的"};
        mTabButtons = new TextView[labels.length];
        for (int i = 0; i < labels.length; i++) {
            final int index = i;
            TextView tab = new TextView(this);
            tab.setText(labels[i]);
            tab.setTextSize(15);
            tab.setTextColor(0xFF666666);
            tab.setGravity(Gravity.CENTER);
            tab.setPadding(0, dp(12), 0, dp(12));
            tab.setOnClickListener(v -> selectTab(index));
            tabBar.addView(
                    tab,
                    new LinearLayout.LayoutParams(
                            0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));
            mTabButtons[i] = tab;
        }
        return tabBar;
    }

    private void selectTab(int tab) {
        if (mRoomView != null) {
            mRoomView.setVisibility(tab == TAB_ROOM ? View.VISIBLE : View.GONE);
        }
        if (mProfileView != null) {
            mProfileView.setVisibility(tab == TAB_PROFILE ? View.VISIBLE : View.GONE);
        }
        if (mTabButtons != null) {
            for (int i = 0; i < mTabButtons.length; i++) {
                boolean selected = i == tab;
                mTabButtons[i].setTextColor(selected ? 0xFF111111 : 0xFF666666);
                mTabButtons[i].setTypeface(
                        null, selected ? Typeface.BOLD : Typeface.NORMAL);
            }
        }
        if (tab == TAB_PROFILE && mRuntime != null) {
            mRuntime.loadSessions();
        }
    }

    // ---------------------------------------------------------------------
    // 房间 / 频道
    // ---------------------------------------------------------------------

    private FrameLayout buildRoomView() {
        FrameLayout room = new FrameLayout(this);
        room.setBackgroundColor(0xFFF5F5F5);

        mChannelListView = buildChannelListView();
        mChatView = buildChatView();
        mChatView.setVisibility(View.GONE);

        room.addView(mChannelListView, matchParent());
        room.addView(mChatView, matchParent());
        return room;
    }

    private View buildChannelListView() {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xFFF5F5F5);

        LinearLayout banner = new LinearLayout(this);
        banner.setOrientation(LinearLayout.VERTICAL);
        banner.setGravity(Gravity.BOTTOM);
        banner.setPadding(dp(20), dp(20), dp(20), dp(16));
        GradientDrawable bannerBackground = new GradientDrawable(
                GradientDrawable.Orientation.TL_BR,
                new int[] {0xFF3F51B5, 0xFF7E57C2});
        banner.setBackground(bannerBackground);

        mRoomTitleView = new TextView(this);
        mRoomTitleView.setText(DEFAULT_ROOM_NAME);
        mRoomTitleView.setTextSize(26);
        mRoomTitleView.setTextColor(Color.WHITE);
        mRoomTitleView.setTypeface(Typeface.DEFAULT_BOLD);
        banner.addView(mRoomTitleView, matchWidthWrap());

        TextView roomSubtitle = new TextView(this);
        roomSubtitle.setText("房间");
        roomSubtitle.setTextSize(14);
        roomSubtitle.setTextColor(0xCCFFFFFF);
        roomSubtitle.setPadding(0, dp(4), 0, 0);
        banner.addView(roomSubtitle, matchWidthWrap());

        root.addView(banner, matchWidthHeight(dp(160)));

        mChannelGroupsContainer = new LinearLayout(this);
        mChannelGroupsContainer.setOrientation(LinearLayout.VERTICAL);
        mChannelGroupsContainer.setPadding(dp(12), dp(12), dp(12), dp(8));
        root.addView(mChannelGroupsContainer, matchWidthWrap());

        Button createChannel = new Button(this);
        createChannel.setText("新建频道");
        createChannel.setOnClickListener(v -> showCreateChannelDialog());
        root.addView(createChannel, matchWidthWrapWithTop(dp(8)));

        renderChannelList();

        scroll.addView(root, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return scroll;
    }

    private void applyChannelsPayload(String payload) {
        try {
            JSONObject root = new JSONObject(payload);
            JSONArray channels = root.optJSONArray("channels");
            mChannelGroups.clear();
            ChannelGroup textGroup = new ChannelGroup("文字频道", false);
            ChannelGroup voiceGroup = new ChannelGroup("语音频道", true);
            mChannelGroups.add(textGroup);
            mChannelGroups.add(voiceGroup);
            mGroupExpanded.putIfAbsent(textGroup.name, true);
            mGroupExpanded.putIfAbsent(voiceGroup.name, true);

            if (channels != null) {
                for (int i = 0; i < channels.length(); i++) {
                    JSONObject source = channels.optJSONObject(i);
                    if (source == null) {
                        continue;
                    }
                    Channel channel = new Channel(source);
                    if (channel.id.isEmpty()) {
                        continue;
                    }
                    (channel.voice ? voiceGroup : textGroup).channels.add(channel);
                }
            }

            if (mCurrentChannel != null) {
                Channel updated = findChannel(mCurrentChannel.id);
                if (updated != null) {
                    mCurrentChannel = updated;
                    updateChatHeader();
                    updateChatControls();
                } else {
                    closeChat();
                }
            }
            renderChannelList();

            if (mPendingOpenChannelId != null) {
                String pending = mPendingOpenChannelId;
                mPendingOpenChannelId = null;
                requestOpenChannel(pending);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.chat] bad room.channels payload");
        }
    }

    private Channel findChannel(String channelId) {
        for (ChannelGroup group : mChannelGroups) {
            for (Channel channel : group.channels) {
                if (channel.id.equals(channelId)) {
                    return channel;
                }
            }
        }
        return null;
    }

    private void requestOpenChannel(String channelId) {
        if (channelId == null || channelId.isEmpty() || mRuntime == null) {
            return;
        }
        Channel channel = findChannel(channelId);
        if (channel == null) {
            mPendingOpenChannelId = channelId;
            return;
        }
        if (channel.voice) {
            toast(channel.canJoinVoice() ? "语音/屏幕共享频道开发中" : "暂无语音权限");
            return;
        }
        mPendingOpenChannelId = null;
        mRuntime.openChannel(channel.id);
    }

    private void renderChannelList() {
        if (mChannelGroupsContainer == null) {
            return;
        }
        mChannelGroupsContainer.removeAllViews();

        if (mChannelGroups.isEmpty()) {
            TextView loading = new TextView(this);
            loading.setText("正在加载频道…");
            loading.setTextSize(13);
            loading.setTextColor(0xFF888888);
            loading.setGravity(Gravity.CENTER);
            loading.setPadding(0, dp(20), 0, dp(20));
            mChannelGroupsContainer.addView(loading, matchWidthWrap());
            return;
        }

        boolean anyChannel = false;
        for (ChannelGroup group : mChannelGroups) {
            anyChannel = anyChannel || !group.channels.isEmpty();
        }
        if (!anyChannel) {
            TextView empty = new TextView(this);
            empty.setText("暂无频道");
            empty.setTextSize(13);
            empty.setTextColor(0xFF888888);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(20), 0, dp(20));
            mChannelGroupsContainer.addView(empty, matchWidthWrap());
            return;
        }

        for (ChannelGroup group : mChannelGroups) {
            LinearLayout header = new LinearLayout(this);
            header.setOrientation(LinearLayout.HORIZONTAL);
            header.setGravity(Gravity.CENTER_VERTICAL);
            header.setPadding(dp(4), dp(10), dp(4), dp(6));
            header.setOnClickListener(
                    v -> {
                        mGroupExpanded.put(
                                group.name,
                                !mGroupExpanded.getOrDefault(group.name, true));
                        renderChannelList();
                    });

            boolean expanded = mGroupExpanded.getOrDefault(group.name, true);
            TextView arrow = new TextView(this);
            arrow.setText(expanded ? "▾" : "▸");
            arrow.setTextSize(14);
            arrow.setTextColor(0xFF666666);
            arrow.setPadding(0, 0, dp(6), 0);
            header.addView(arrow);

            TextView title = new TextView(this);
            title.setText(group.name);
            title.setTextSize(13);
            title.setTextColor(0xFF666666);
            title.setTypeface(Typeface.DEFAULT_BOLD);
            header.addView(title);

            mChannelGroupsContainer.addView(header, matchWidthWrap());

            LinearLayout channelContainer = new LinearLayout(this);
            channelContainer.setOrientation(LinearLayout.VERTICAL);
            channelContainer.setVisibility(expanded ? View.VISIBLE : View.GONE);
            for (Channel channel : group.channels) {
                addChannelRow(channelContainer, channel);
            }
            mChannelGroupsContainer.addView(channelContainer, matchWidthWrap());
        }
    }

    private void addChannelRow(LinearLayout parent, Channel channel) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(10), dp(10), dp(10), dp(10));
        row.setBackgroundColor(0x00000000);
        row.setOnClickListener(
                v -> {
                    if (channel.voice) {
                        toast(channel.canJoinVoice()
                                ? "语音/屏幕共享频道开发中"
                                : "暂无语音权限");
                    } else {
                        requestOpenChannel(channel.id);
                    }
                });

        TextView badge = new TextView(this);
        badge.setText(channel.voice ? "语音" : "文字");
        badge.setTextSize(10);
        badge.setTextColor(0xFFFFFFFF);
        badge.setGravity(Gravity.CENTER);
        GradientDrawable badgeBackground = new GradientDrawable();
        badgeBackground.setColor(channel.voice ? 0xFF7E57C2 : 0xFF3F51B5);
        badgeBackground.setCornerRadius(dp(4));
        badge.setBackground(badgeBackground);
        badge.setPadding(dp(6), dp(2), dp(6), dp(2));
        row.addView(badge);

        TextView name = new TextView(this);
        name.setText(channel.name);
        name.setTextSize(15);
        name.setTextColor(0xFF222222);
        name.setPadding(dp(10), 0, 0, 0);
        row.addView(
                name,
                new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));

        TextView capacity = new TextView(this);
        String capacityText = channel.memberCount + "/" + channel.capacity;
        if (channel.joined) {
            capacityText += " · 已加入";
        }
        capacity.setText(capacityText);
        capacity.setTextSize(12);
        capacity.setTextColor(0xFF999999);
        row.addView(capacity);

        parent.addView(row, matchWidthWrap());
    }

    private void showCreateChannelDialog() {
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText nameInput = new EditText(this);
        nameInput.setHint("频道名称");
        nameInput.setSingleLine(true);
        form.addView(nameInput, matchWidthWrap());

        RadioGroup typeGroup = new RadioGroup(this);
        typeGroup.setOrientation(LinearLayout.HORIZONTAL);

        RadioButton textButton = new RadioButton(this);
        textButton.setText("文字频道");
        textButton.setId(View.generateViewId());
        typeGroup.addView(textButton);

        RadioButton voiceButton = new RadioButton(this);
        voiceButton.setText("语音频道");
        voiceButton.setId(View.generateViewId());
        typeGroup.addView(voiceButton);

        typeGroup.check(textButton.getId());
        form.addView(typeGroup, matchWidthWrap());

        new AlertDialog.Builder(this)
                .setTitle("新建频道")
                .setView(form)
                .setPositiveButton(
                        "创建",
                        (dialog, which) -> {
                            String name = nameInput.getText().toString().trim();
                            if (name.isEmpty()) {
                                toast("请输入频道名称");
                                return;
                            }
                            boolean voice = typeGroup.getCheckedRadioButtonId()
                                    == voiceButton.getId();
                            if (mRuntime == null) {
                                toast("正在启动，请稍候");
                                return;
                            }
                            mRuntime.createChannel(name, voice ? "voice" : "text");
                            toast("正在创建频道…");
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    // ---------------------------------------------------------------------
    // 文字频道聊天
    // ---------------------------------------------------------------------

    private View buildChatView() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xFFF5F5F5);

        LinearLayout topBar = new LinearLayout(this);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setPadding(dp(8), dp(8), dp(12), dp(8));
        topBar.setBackgroundColor(0xFFFFFFFF);

        TextView back = new TextView(this);
        back.setText("返回");
        back.setTextSize(14);
        back.setTextColor(0xFF3F51B5);
        back.setPadding(dp(8), dp(8), dp(12), dp(8));
        back.setOnClickListener(v -> closeChat());
        topBar.addView(back);

        LinearLayout titleContainer = new LinearLayout(this);
        titleContainer.setOrientation(LinearLayout.VERTICAL);
        mChatTitle = new TextView(this);
        mChatTitle.setText("文字频道");
        mChatTitle.setTextSize(17);
        mChatTitle.setTextColor(0xFF222222);
        mChatTitle.setTypeface(Typeface.DEFAULT_BOLD);
        titleContainer.addView(mChatTitle);
        mChatSubtitle = new TextView(this);
        mChatSubtitle.setTextSize(11);
        mChatSubtitle.setTextColor(0xFF888888);
        titleContainer.addView(mChatSubtitle);
        topBar.addView(
                titleContainer,
                new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));

        root.addView(topBar);

        mMessageScroll = new ScrollView(this);
        mMessageScroll.setFillViewport(true);
        mMessageList = new LinearLayout(this);
        mMessageList.setOrientation(LinearLayout.VERTICAL);
        mMessageList.setPadding(dp(12), dp(12), dp(12), dp(12));
        mMessageScroll.addView(
                mMessageList,
                new FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(
                mMessageScroll,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, 0, /* weight= */ 1f));

        LinearLayout inputBar = new LinearLayout(this);
        inputBar.setOrientation(LinearLayout.HORIZONTAL);
        inputBar.setGravity(Gravity.CENTER_VERTICAL);
        inputBar.setPadding(dp(8), dp(6), dp(8), dp(6));
        inputBar.setBackgroundColor(0xFFFFFFFF);

        mChatInput = new EditText(this);
        mChatInput.setHint("发消息…");
        mChatInput.setTextSize(15);
        mChatInput.setMaxLines(4);
        mChatInput.setInputType(
                InputType.TYPE_CLASS_TEXT
                        | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES
                        | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
        mChatInput.setImeOptions(EditorInfo.IME_ACTION_SEND);
        mChatInput.setOnEditorActionListener(
                (v, actionId, event) -> {
                    if (actionId == EditorInfo.IME_ACTION_SEND) {
                        sendChat();
                        return true;
                    }
                    return false;
                });
        inputBar.addView(
                mChatInput,
                new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));

        mChatSendButton = new Button(this);
        mChatSendButton.setText("发送");
        mChatSendButton.setOnClickListener(v -> sendChat());
        inputBar.addView(mChatSendButton);

        root.addView(inputBar);
        return root;
    }

    private void openChat(Channel channel) {
        mCurrentChannel = channel;
        mChannelListView.setVisibility(View.GONE);
        mChatView.setVisibility(View.VISIBLE);
        updateChatHeader();
        updateChatControls();
        renderMessages();
    }

    private void updateChatHeader() {
        if (mCurrentChannel == null) {
            return;
        }
        if (mChatTitle != null) {
            mChatTitle.setText(mCurrentChannel.name);
        }
        if (mChatSubtitle != null) {
            String subtitle = mCurrentChannel.voice ? "语音频道" : "文字频道";
            subtitle += " · " + mCurrentChannel.memberCount
                    + "/" + mCurrentChannel.capacity;
            mChatSubtitle.setText(subtitle);
        }
    }

    private void updateChatControls() {
        boolean online = mSignalingReady && mRoomJoined;
        boolean canSend = mCurrentChannel != null
                && !mCurrentChannel.voice
                && mCurrentChannel.canSendText();
        if (mChatInput != null) {
            mChatInput.setEnabled(canSend);
            String hint = "发消息…";
            if (mCurrentChannel != null && !mCurrentChannel.canSendText()) {
                hint = "暂无发送权限";
            } else if (!online) {
                hint = "离线，消息将在联网后发送";
            }
            mChatInput.setHint(hint);
        }
        if (mChatSendButton != null) {
            mChatSendButton.setEnabled(canSend);
        }
    }

    private void closeChat() {
        mCurrentChannel = null;
        mPendingOpenChannelId = null;
        if (mRuntime != null) {
            mRuntime.closeChannel();
        }
        mChatView.setVisibility(View.GONE);
        mChannelListView.setVisibility(View.VISIBLE);
        View focus = getCurrentFocus();
        if (focus != null) {
            InputMethodManager imm =
                    (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) {
                imm.hideSoftInputFromWindow(focus.getWindowToken(), 0);
            }
        }
    }

    private void sendChat() {
        if (mChatInput == null || mRuntime == null || mCurrentChannel == null) {
            return;
        }
        String body = mChatInput.getText().toString().trim();
        if (body.isEmpty()) {
            return;
        }
        if (!mCurrentChannel.canSendText()) {
            toast("暂无发送权限");
            return;
        }
        mRuntime.sendChatMessage(body);
        mChatInput.setText("");
    }

    private void handleMessagePayload(String payload) {
        try {
            JSONObject root = new JSONObject(payload);
            JSONObject message = root.optJSONObject("message");
            if (message == null) {
                return;
            }
            String channelId = message.optString("channel_id", "");
            if (channelId.isEmpty()) {
                channelId = mCurrentChannel == null ? "" : mCurrentChannel.id;
            }
            String id = message.optString("id", "");
            if (id.isEmpty()) {
                id = message.optString("server_seq", "");
            }
            if (channelId.isEmpty() || id.isEmpty()) {
                return;
            }
            Map<String, JSONObject> messages =
                    mMessagesByChannel.computeIfAbsent(
                            channelId, key -> new LinkedHashMap<>());
            messages.put(id, message);
            if (mCurrentChannel != null
                    && channelId.equals(mCurrentChannel.id)
                    && mChatView != null
                    && mChatView.getVisibility() == View.VISIBLE) {
                renderMessages();
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.chat] bad message payload");
        }
    }

    private void handleDeletedMessage(String payload) {
        try {
            JSONObject root = new JSONObject(payload);
            String channelId = root.optString("channel_id", "");
            String messageId = root.optString("message_id", "");
            Map<String, JSONObject> messages = mMessagesByChannel.get(channelId);
            if (messages != null && !messageId.isEmpty()) {
                messages.remove(messageId);
            }
            if (mCurrentChannel != null
                    && channelId.equals(mCurrentChannel.id)
                    && mChatView != null
                    && mChatView.getVisibility() == View.VISIBLE) {
                renderMessages();
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.chat] bad chat.message.deleted payload");
        }
    }

    private void renderMessages() {
        if (mMessageList == null) {
            return;
        }
        mMessageList.removeAllViews();
        Map<String, JSONObject> channelMessages = mCurrentChannel == null
                ? null
                : mMessagesByChannel.get(mCurrentChannel.id);
        if (channelMessages == null || channelMessages.isEmpty()) {
            TextView empty = new TextView(this);
            empty.setText("还没有消息");
            empty.setTextSize(13);
            empty.setTextColor(0xFF999999);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(24), 0, 0);
            mMessageList.addView(empty, matchWidthWrap());
            return;
        }

        List<JSONObject> messages = new ArrayList<>(channelMessages.values());
        Collections.sort(
                messages,
                (a, b) -> {
                    long seqA = (long) a.optDouble("server_seq", 0);
                    long seqB = (long) b.optDouble("server_seq", 0);
                    boolean ackedA = seqA > 0;
                    boolean ackedB = seqB > 0;
                    if (ackedA != ackedB) {
                        return ackedA ? -1 : 1;
                    }
                    if (ackedA) {
                        return Long.compare(seqA, seqB);
                    }
                    return Double.compare(
                            a.optDouble("created_at_ms", 0),
                            b.optDouble("created_at_ms", 0));
                });

        for (JSONObject message : messages) {
            addMessageView(message);
        }
        scrollMessagesToBottom();
    }

    private void addMessageView(JSONObject message) {
        String senderId = message.optString("sender_id", "");
        String senderName = message.optString("sender_name", "");
        String body = message.optString("body", "");
        String kind = message.optString("kind", "text");
        String status = message.optString("status", "sent");
        boolean mine = !mCurrentUserId.isEmpty() && mCurrentUserId.equals(senderId);

        if (body.isEmpty()) {
            if ("image".equals(kind)) {
                body = "[图片]";
            } else if ("video".equals(kind)) {
                body = "[视频]";
            } else if ("file".equals(kind)) {
                body = "[文件]";
            }
        }

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(mine ? Gravity.END : Gravity.START);
        row.setPadding(0, dp(4), 0, dp(4));

        LinearLayout bubble = new LinearLayout(this);
        bubble.setOrientation(LinearLayout.VERTICAL);
        bubble.setPadding(dp(10), dp(8), dp(10), dp(8));
        GradientDrawable background = new GradientDrawable();
        background.setColor(mine ? 0xFFDCF8C6 : 0xFFFFFFFF);
        background.setCornerRadius(dp(10));
        bubble.setBackground(background);

        if (!mine) {
            TextView sender = new TextView(this);
            sender.setText(senderName.isEmpty() ? senderId : senderName);
            sender.setTextSize(11);
            sender.setTextColor(0xFF888888);
            sender.setPadding(0, 0, 0, dp(2));
            bubble.addView(sender);
        }

        TextView text = new TextView(this);
        text.setText(body);
        text.setTextSize(15);
        text.setTextColor(0xFF222222);
        text.setMaxWidth(dp(260));
        bubble.addView(text);

        if (mine && ("pending".equals(status) || "failed".equals(status))) {
            TextView statusView = new TextView(this);
            boolean pending = "pending".equals(status);
            boolean online = mSignalingReady && mRoomJoined;
            statusView.setText(pending ? (online ? "发送中…" : "待发送") : "发送失败");
            statusView.setTextSize(10);
            statusView.setTextColor("failed".equals(status) ? 0xFFB00020 : 0xFF888888);
            statusView.setPadding(0, dp(2), 0, 0);
            bubble.addView(statusView);
        }

        bubble.setOnLongClickListener(
                v -> {
                    showMessageActions(bubble, message);
                    return true;
                });
        row.addView(bubble);
        mMessageList.addView(row, matchWidthWrap());
    }

    private void registerMessageActionProviders() {
        mMessageActionProviders.put("text", this::addTextMessageActions);
        mMessageActionProviders.put("image", this::addImageMessageActions);
        mMessageActionProviders.put("video", this::addVideoMessageActions);
        mMessageActionProviders.put("file", this::addFileMessageActions);
    }

    private void addTextMessageActions(
            List<MessageAction> actions, JSONObject message) {}

    private void addImageMessageActions(
            List<MessageAction> actions, JSONObject message) {}

    private void addVideoMessageActions(
            List<MessageAction> actions, JSONObject message) {}

    private void addFileMessageActions(
            List<MessageAction> actions, JSONObject message) {}

    private void showMessageActions(View anchor, JSONObject message) {
        List<MessageAction> actions = new ArrayList<>();
        String copyText = messageCopyText(message);
        if (!copyText.isEmpty()) {
            actions.add(new MessageAction("复制", () -> copyMessageText(copyText)));
        }
        String kind = message.optString("kind", "text");
        MessageActionProvider provider = mMessageActionProviders.get(kind);
        if (provider != null) {
            provider.addActions(actions, message);
        }
        if (isMine(message)) {
            actions.add(new MessageAction("删除", () -> confirmDeleteMessage(message)));
        }
        if (actions.isEmpty()) {
            return;
        }

        PopupMenu menu = new PopupMenu(this, anchor);
        for (int i = 0; i < actions.size(); i++) {
            menu.getMenu().add(0, i, i, actions.get(i).label);
        }
        menu.setOnMenuItemClickListener(
                item -> {
                    int index = item.getItemId();
                    if (index >= 0 && index < actions.size()) {
                        actions.get(index).action.run();
                    }
                    return true;
                });
        menu.show();
    }

    private boolean isMine(JSONObject message) {
        String senderId = message.optString("sender_id", "");
        return !mCurrentUserId.isEmpty() && mCurrentUserId.equals(senderId);
    }

    private String messageCopyText(JSONObject message) {
        String body = message.optString("body", "");
        if (!body.isEmpty()) {
            return body;
        }
        JSONArray attachments = message.optJSONArray("attachments");
        if (attachments != null && attachments.length() > 0) {
            JSONObject attachment = attachments.optJSONObject(0);
            if (attachment != null) {
                String url = attachment.optString("download_url", "");
                if (!url.isEmpty()) {
                    return url;
                }
                return attachment.optString("name", "");
            }
        }
        return "";
    }

    private void copyMessageText(String text) {
        ClipboardManager clipboard =
                (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (clipboard == null) {
            toast("复制失败");
            return;
        }
        clipboard.setPrimaryClip(ClipData.newPlainText("Velo 消息", text));
        toast("已复制");
    }

    private void confirmDeleteMessage(JSONObject message) {
        String id = message.optString("id", "");
        if (id.isEmpty() || mRuntime == null) {
            return;
        }
        new AlertDialog.Builder(this)
                .setMessage("删除这条消息？")
                .setPositiveButton(
                        "删除",
                        (dialog, which) -> mRuntime.deleteMessage(id))
                .setNegativeButton("取消", null)
                .show();
    }

    private void scrollMessagesToBottom() {
        if (mMessageScroll != null) {
            mMessageScroll.post(() -> mMessageScroll.fullScroll(View.FOCUS_DOWN));
        }
    }

    // ---------------------------------------------------------------------
    // 我的
    // ---------------------------------------------------------------------

    private View buildProfileView() {
        ScrollView scroll = new ScrollView(this);
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setGravity(Gravity.CENTER_HORIZONTAL);
        view.setPadding(dp(24), dp(24), dp(24), dp(24));
        view.setBackgroundColor(0xFFF5F5F5);

        mProfileNameView = new TextView(this);
        mProfileNameView.setText("未登录");
        mProfileNameView.setTextSize(24);
        mProfileNameView.setTextColor(0xFF222222);
        mProfileNameView.setTypeface(Typeface.DEFAULT_BOLD);
        view.addView(mProfileNameView);

        mProfileSubtitleView = new TextView(this);
        mProfileSubtitleView.setTextSize(14);
        mProfileSubtitleView.setTextColor(0xFF666666);
        mProfileSubtitleView.setPadding(0, dp(6), 0, dp(16));
        view.addView(mProfileSubtitleView);

        Button refresh = new Button(this);
        refresh.setText("刷新设备列表");
        refresh.setOnClickListener(
                v -> {
                    if (mRuntime != null) {
                        mRuntime.loadSessions();
                    }
                });
        view.addView(refresh, matchWidthWrapWithTop(dp(12)));

        mSessionsContainer = new LinearLayout(this);
        mSessionsContainer.setOrientation(LinearLayout.VERTICAL);
        mSessionsContainer.setPadding(0, dp(8), 0, dp(8));
        TextView hint = new TextView(this);
        hint.setText("点击“刷新设备列表”查看登录设备");
        hint.setTextSize(13);
        hint.setTextColor(0xFF888888);
        mSessionsContainer.addView(hint, matchWidthWrap());
        view.addView(mSessionsContainer, matchWidthWrap());

        Button changePassword = new Button(this);
        changePassword.setText("修改密码");
        changePassword.setOnClickListener(v -> showChangePasswordDialog());
        view.addView(changePassword, matchWidthWrapWithTop(dp(12)));

        Button logoutAll = new Button(this);
        logoutAll.setText("在所有设备退出登录");
        logoutAll.setOnClickListener(v -> confirmLogoutAll());
        view.addView(logoutAll, matchWidthWrapWithTop(dp(8)));

        Button logout = new Button(this);
        logout.setText("退出登录");
        logout.setOnClickListener(v -> confirmLogout());
        view.addView(logout, matchWidthWrapWithTop(dp(8)));

        scroll.addView(view, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return scroll;
    }

    private void confirmLogout() {
        new AlertDialog.Builder(this)
                .setMessage("确定退出登录？")
                .setPositiveButton(
                        "退出",
                        (dialog, which) -> {
                            if (mRuntime != null) {
                                mRuntime.logout();
                            }
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void confirmLogoutAll() {
        new AlertDialog.Builder(this)
                .setMessage("在所有设备退出登录？其他设备会立即下线。")
                .setPositiveButton(
                        "全部退出",
                        (dialog, which) -> {
                            if (mRuntime != null) {
                                mRuntime.logoutAll();
                            }
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void showChangePasswordDialog() {
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText oldInput = new EditText(this);
        oldInput.setHint("当前密码");
        oldInput.setSingleLine(true);
        oldInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        form.addView(oldInput, matchWidthWrap());

        EditText newInput = new EditText(this);
        newInput.setHint("新密码（至少 8 位）");
        newInput.setSingleLine(true);
        newInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        form.addView(newInput, matchWidthWrap());

        new AlertDialog.Builder(this)
                .setTitle("修改密码")
                .setView(form)
                .setPositiveButton(
                        "确认",
                        (dialog, which) -> {
                            String oldPassword = oldInput.getText().toString();
                            String newPassword = newInput.getText().toString();
                            if (oldPassword.isEmpty() || newPassword.length() < 8) {
                                toast("请输入当前密码，新密码至少 8 位");
                                return;
                            }
                            if (mRuntime != null) {
                                mRuntime.changePassword(oldPassword, newPassword);
                            }
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void renderSessions(String payload) {
        if (mSessionsContainer == null) {
            return;
        }
        mSessionsContainer.removeAllViews();
        try {
            JSONArray sessions = new JSONObject(payload).optJSONArray("sessions");
            if (sessions == null || sessions.length() == 0) {
                TextView empty = new TextView(this);
                empty.setText("暂无活跃设备");
                empty.setTextSize(13);
                empty.setTextColor(0xFF888888);
                mSessionsContainer.addView(empty, matchWidthWrap());
                return;
            }
            for (int i = 0; i < sessions.length(); i++) {
                JSONObject session = sessions.optJSONObject(i);
                if (session != null) {
                    addSessionRow(session);
                }
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.auth] bad auth.sessions payload");
            toast("设备列表解析失败");
        }
    }

    private void addSessionRow(JSONObject session) {
        String id = session.optString("id", "");
        String name = session.optString("device_name", "");
        if (name.isEmpty()) {
            name = session.optString("device_id", "未知设备");
        }
        String platform = session.optString("platform", "");
        boolean current = session.optBoolean("current", false);

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(6), 0, dp(6));

        TextView label = new TextView(this);
        String text = name + (platform.isEmpty() ? "" : " · " + platform);
        if (current) {
            text += "（当前设备）";
        }
        label.setText(text);
        label.setTextSize(14);
        label.setTextColor(0xFF222222);
        row.addView(
                label,
                new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));

        if (!current) {
            Button revoke = new Button(this);
            revoke.setText("下线");
            revoke.setOnClickListener(
                    v -> {
                        if (mRuntime != null) {
                            mRuntime.revokeSession(id);
                        }
                    });
            row.addView(revoke);
        }
        mSessionsContainer.addView(row, matchWidthWrap());
    }

    // ---------------------------------------------------------------------
    // 认证事件 / 状态
    // ---------------------------------------------------------------------

    private void submitAuth() {
        if (mRuntime == null) {
            showAuthError("正在启动，请稍候");
            return;
        }
        String username = mUsernameInput.getText().toString().trim();
        String password = mPasswordInput.getText().toString();
        if (username.isEmpty() || password.isEmpty()) {
            showAuthError("请输入用户名和密码");
            return;
        }

        hideAuthError();
        setAuthBusy(true, "登录中…");
        VeloApplication app = (VeloApplication) getApplication();
        mRuntime.login(
                username,
                password,
                app.getVeloDeviceId(),
                DeviceInfo.getDeviceName(),
                DeviceInfo.getPlatform());
    }

    private void applyAuthStatePayload(String payload) {
        String state = "";
        if (payload != null && !payload.isEmpty()) {
            try {
                state = new JSONObject(payload).optString("state", "");
            } catch (JSONException e) {
                VeloLog.w(TAG, "[velo.auth] bad auth.state payload");
            }
        }
        if (state.isEmpty()) {
            if (mRuntime == null) {
                state = "starting";
            } else {
                state = mRuntime.getAuthState();
                if (state.isEmpty() || "uninitialized".equals(state)) {
                    state = "starting";
                }
            }
        }

        switch (state) {
            case "logged_in":
                dismissForcedPasswordDialog();
                showAuthScreen(false);
                applyAuthUserPayload(
                        ((VeloApplication) getApplication()).getLastAuthUserJson());
                selectTab(TAB_ROOM);
                break;
            case "password_change_required":
                showAuthScreen(true);
                setAuthBusy(false, "");
                mAuthRetryButton.setVisibility(View.GONE);
                showForcedPasswordChangeDialog();
                break;
            case "restoring":
                showAuthScreen(true);
                setAuthBusy(true, "正在恢复登录状态…");
                mAuthRetryButton.setVisibility(View.GONE);
                break;
            case "authenticating":
                showAuthScreen(true);
                setAuthBusy(true, "登录中…");
                hideAuthError();
                mAuthRetryButton.setVisibility(View.GONE);
                break;
            case "logging_out":
                dismissForcedPasswordDialog();
                showAuthScreen(true);
                setAuthBusy(true, "正在退出…");
                mAuthRetryButton.setVisibility(View.GONE);
                resetRoomState();
                break;
            case "network_unavailable":
                showAuthScreen(true);
                setAuthBusy(false, "");
                mAuthRetryButton.setVisibility(View.VISIBLE);
                showAuthError("网络不可用，请检查网络后重试");
                break;
            case "starting":
                showAuthScreen(true);
                setAuthBusy(true, "正在启动…");
                mAuthRetryButton.setVisibility(View.GONE);
                break;
            case "logged_out":
            default:
                dismissForcedPasswordDialog();
                showAuthScreen(true);
                setAuthBusy(false, "");
                mAuthRetryButton.setVisibility(View.GONE);
                resetRoomState();
                break;
        }
    }

    private void showForcedPasswordChangeDialog() {
        if (mForcedPasswordDialog != null && mForcedPasswordDialog.isShowing()) {
            return;
        }
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText oldInput = new EditText(this);
        oldInput.setHint("初始密码");
        oldInput.setSingleLine(true);
        oldInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        form.addView(oldInput, matchWidthWrap());

        EditText newInput = new EditText(this);
        newInput.setHint("新密码（至少 8 位）");
        newInput.setSingleLine(true);
        newInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        form.addView(newInput, matchWidthWrap());

        AlertDialog dialog =
                new AlertDialog.Builder(this)
                        .setTitle("请修改初始密码")
                        .setMessage("首次登录或密码已被管理员重置，请设置新密码。")
                        .setView(form)
                        .setCancelable(false)
                        .setPositiveButton("确认修改", null)
                        .setNegativeButton(
                                "退出登录",
                                (d, which) -> {
                                    if (mRuntime != null) {
                                        mRuntime.logout();
                                    }
                                })
                        .create();
        dialog.setOnShowListener(
                ignored -> {
                    dialog.getButton(AlertDialog.BUTTON_POSITIVE)
                            .setOnClickListener(
                                    v -> {
                                        String oldPassword =
                                                oldInput.getText().toString();
                                        String newPassword =
                                                newInput.getText().toString();
                                        if (oldPassword.isEmpty()
                                                || newPassword.length() < 8) {
                                            toast("请输入初始密码，新密码至少 8 位");
                                            return;
                                        }
                                        if (mRuntime != null) {
                                            mRuntime.changePassword(
                                                    oldPassword, newPassword);
                                        }
                                    });
                });
        dialog.setOnDismissListener(ignored -> mForcedPasswordDialog = null);
        mForcedPasswordDialog = dialog;
        dialog.show();
    }

    private void dismissForcedPasswordDialog() {
        if (mForcedPasswordDialog != null && mForcedPasswordDialog.isShowing()) {
            mForcedPasswordDialog.dismiss();
        }
        mForcedPasswordDialog = null;
    }

    private void resetRoomState() {
        mSignalingReady = false;
        mRoomJoined = false;
        mCurrentUserId = "";
        mPendingOpenChannelId = null;
        mMessagesByChannel.clear();
        if (mChatView != null && mChatView.getVisibility() == View.VISIBLE) {
            closeChat();
        }
        mChannelGroups.clear();
        mGroupExpanded.clear();
        renderChannelList();
        if (mMessageList != null) {
            renderMessages();
        }
    }

    private void applyAuthUserPayload(String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject user = new JSONObject(payload);
            String username = user.optString("username", "");
            String displayName = user.optString("display_name", "");
            mCurrentUserId = user.optString("id", "");
            if (displayName.isEmpty()) {
                displayName = username;
            }
            if (mProfileNameView != null) {
                mProfileNameView.setText(displayName);
            }
            if (mProfileSubtitleView != null) {
                mProfileSubtitleView.setText(username.isEmpty() ? "" : "@" + username);
            }
            if (mChatView != null && mChatView.getVisibility() == View.VISIBLE) {
                renderMessages();
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.auth] bad auth.user payload");
        }
    }

    private void handleAuthError(String payload) {
        showAuthError(errorMessageFromPayload(payload));
    }

    private String errorMessageFromPayload(String payload) {
        String code = "";
        String message = "";
        try {
            JSONObject error = new JSONObject(payload);
            code = error.optString("code", "");
            message = error.optString("message", "");
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.auth] bad auth error payload");
        }
        return mapAuthError(code, message);
    }

    private boolean payloadContainsChannel(String payload, String channelId) {
        try {
            JSONObject root = new JSONObject(payload);
            return channelId.equals(root.optString("channel_id", ""));
        } catch (JSONException e) {
            return false;
        }
    }

    private String chatErrorMessage(String payload) {
        try {
            JSONObject error = new JSONObject(payload);
            return mapAuthError(
                    error.optString("code", ""),
                    error.optString("message", ""));
        } catch (JSONException e) {
            return "操作失败，请重试";
        }
    }

    private String mapAuthError(String code, String message) {
        switch (code) {
            case "invalid_credentials":
                return "用户名或密码错误";
            case "invalid_old_password":
                return "当前密码错误";
            case "username_taken":
                return "用户名已被占用";
            case "rate_limited":
                return "尝试过于频繁，请稍后再试";
            case "network_error":
                return "网络请求失败，请检查网络";
            case "storage_error":
                return "本地凭证保存失败，请重试";
            case "session_invalid":
                return "登录已失效，请重新登录";
            case "registration_disabled":
                return "注册已关闭，请联系管理员获取账号";
            case "password_change_required":
                return "请先修改初始密码";
            case "session_not_found":
                return "设备会话不存在";
            case "attachments_not_supported":
                return "附件发送暂未接入";
            case "channel_full":
                return "频道已满（最多 20 人）";
            case "channel_exists":
                return "频道名称已存在";
            case "invalid_channel_name":
                return "频道名称不合法";
            case "invalid_channel":
                return "频道不存在";
            case "invalid_channel_kind":
                return "该频道不支持文字消息";
            case "not_in_channel":
                return "请先加入频道";
            case "invalid_room":
                return "房间不存在";
            case "not_in_room":
                return "尚未加入房间";
            case "invalid_message":
                return "消息内容不合法";
            case "message_too_large":
                return "消息过长（最多 4096 字节）";
            case "delete_offline":
                return "离线时暂不能删除已发送消息";
            case "message_not_deletable":
                return "只能删除自己发送的消息";
            case "delete_failed":
                return "删除失败，请重试";
            case "invalid_request":
                return "请求参数不合法";
            default:
                return message.isEmpty() ? "操作失败，请重试" : message;
        }
    }

    private void setAuthBusy(boolean busy, String status) {
        mAuthProgress.setVisibility(busy ? View.VISIBLE : View.GONE);
        mAuthStatusView.setText(status == null ? "" : status);
        mAuthStatusView.setVisibility(
                status != null && !status.isEmpty() ? View.VISIBLE : View.GONE);
        mUsernameInput.setEnabled(!busy);
        mPasswordInput.setEnabled(!busy);
        mAuthPrimaryButton.setEnabled(!busy);
        mAuthSwitchButton.setEnabled(!busy);
    }

    private void showAuthScreen(boolean show) {
        mAuthView.setVisibility(show ? View.VISIBLE : View.GONE);
        mMainView.setVisibility(show ? View.GONE : View.VISIBLE);
        if (!show) {
            View focus = getCurrentFocus();
            if (focus != null) {
                InputMethodManager imm =
                        (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
                if (imm != null) {
                    imm.hideSoftInputFromWindow(focus.getWindowToken(), 0);
                }
            }
        }
    }

    private void showAuthError(String message) {
        mAuthErrorView.setText(message);
        mAuthErrorView.setVisibility(View.VISIBLE);
    }

    private void hideAuthError() {
        mAuthErrorView.setVisibility(View.GONE);
    }

    // ---------------------------------------------------------------------
    // 事件
    // ---------------------------------------------------------------------

    @Override
    public void onEvent(final String type, final String payload) {
        VeloLog.i(TAG, "[velo.chromium] event: " + type + " " + payload);
        switch (type) {
            case "auth.state":
                applyAuthStatePayload(payload);
                break;
            case "auth.user":
                applyAuthUserPayload(payload);
                break;
            case "auth.error":
                handleAuthError(payload);
                break;
            case "auth.offline":
                toast("离线模式：显示本地消息");
                break;
            case "auth.sessions":
                renderSessions(payload);
                break;
            case "auth.sessions.error":
                toast(errorMessageFromPayload(payload));
                break;
            case "auth.session.revoked":
                toast("设备已下线");
                break;
            case "auth.password.changed":
                dismissForcedPasswordDialog();
                toast("密码已修改");
                break;
            case "auth.password.error":
                toast(errorMessageFromPayload(payload));
                break;
            case "signaling.state":
                try {
                    JSONObject state = new JSONObject(payload);
                    mSignalingReady = "ready".equals(state.optString("state", ""));
                    updateChatControls();
                } catch (JSONException e) {
                    VeloLog.w(TAG, "[velo.chat] bad signaling.state payload");
                }
                break;
            case "signaling.reconnect":
                VeloLog.i(TAG, "[velo.chat] reconnect scheduled " + payload);
                break;
            case "signaling.reconnected":
                try {
                    long downtimeMs =
                            (long)
                                    new JSONObject(payload)
                                            .optDouble("downtime_ms", 0);
                    if (downtimeMs >= 10_000) {
                        VeloLog.i(TAG, "[velo.chat] reconnect toast shown");
                        toast("连接已恢复");
                    }
                } catch (JSONException e) {
                    VeloLog.w(TAG, "[velo.chat] bad signaling.reconnected payload");
                }
                break;
            case "room.state":
                try {
                    JSONObject state = new JSONObject(payload);
                    mRoomJoined = state.optBoolean("joined", false);
                    updateChatControls();
                    String roomName = state.optString("room_name", "");
                    if (!roomName.isEmpty() && mRoomTitleView != null) {
                        mRoomTitleView.setText(roomName);
                    }
                    // 断线/离线时保留本地频道与消息；显式登出由 auth 状态清理。
                } catch (JSONException e) {
                    VeloLog.w(TAG, "[velo.chat] bad room.state payload");
                }
                break;
            case "room.channels":
                applyChannelsPayload(payload);
                break;
            case "room.channel.created":
                toast("频道已创建");
                break;
            case "chat.channel.opened":
                try {
                    JSONObject channelJson = new JSONObject(payload).optJSONObject("channel");
                    if (channelJson != null) {
                        openChat(new Channel(channelJson));
                    }
                } catch (JSONException e) {
                    VeloLog.w(TAG, "[velo.chat] bad chat.channel.opened payload");
                }
                break;
            case "chat.channel.closed":
                try {
                    String channelId = new JSONObject(payload).optString("channel_id", "");
                    if (mCurrentChannel != null && mCurrentChannel.id.equals(channelId)) {
                        closeChat();
                    }
                } catch (JSONException e) {
                    VeloLog.w(TAG, "[velo.chat] bad chat.channel.closed payload");
                }
                break;
            case "chat.message.added":
            case "chat.message.updated":
                handleMessagePayload(payload);
                break;
            case "chat.message.deleted":
                handleDeletedMessage(payload);
                break;
            case "chat.history.loaded":
                if (mCurrentChannel != null
                        && payloadContainsChannel(payload, mCurrentChannel.id)
                        && mChatView != null
                        && mChatView.getVisibility() == View.VISIBLE) {
                    renderMessages();
                }
                break;
            case "chat.cleared":
                try {
                    String channelId = new JSONObject(payload).optString("channel_id", "");
                    if (channelId.isEmpty()) {
                        mMessagesByChannel.clear();
                    } else {
                        mMessagesByChannel.remove(channelId);
                    }
                } catch (JSONException e) {
                    mMessagesByChannel.clear();
                }
                if (mChatView != null && mChatView.getVisibility() == View.VISIBLE) {
                    renderMessages();
                }
                break;
            case "chat.error":
                toast(chatErrorMessage(payload));
                break;
            case "upload.progress":
                VeloLog.i(TAG, "[velo.upload] progress " + payload);
                break;
            case "upload.completed":
                VeloLog.i(TAG, "[velo.upload] completed " + payload);
                break;
            case "upload.recreating":
                VeloLog.i(TAG, "[velo.upload] recreating " + payload);
                break;
            case "upload.retrying":
                VeloLog.i(TAG, "[velo.upload] retrying " + payload);
                break;
            case "upload.failed":
                VeloLog.w(TAG, "[velo.upload] failed " + payload);
                break;
            case "upload.canceled":
                VeloLog.i(TAG, "[velo.upload] canceled " + payload);
                break;
            case "download.progress":
                VeloLog.i(TAG, "[velo.download] progress " + payload);
                break;
            case "download.completed":
                VeloLog.i(TAG, "[velo.download] completed " + payload);
                break;
            case "download.retrying":
                VeloLog.i(TAG, "[velo.download] retrying " + payload);
                break;
            case "download.failed":
                VeloLog.w(TAG, "[velo.download] failed " + payload);
                break;
            case "download.canceled":
                VeloLog.i(TAG, "[velo.download] canceled " + payload);
                break;
            default:
                break;
        }
    }

    // ---------------------------------------------------------------------
    // 调试
    // ---------------------------------------------------------------------

    private void maybeRunAuthDebugCommand(VeloApplication app, boolean force) {
        if (mAuthDebugCommandRan || mRuntime == null) {
            return;
        }
        if (!isDebuggable()) {
            return;
        }
        String mode = getIntent().getStringExtra(EXTRA_AUTH_MODE);
        if (mode == null) {
            return;
        }
        if (!force && app.hasAuthDebugCommandExecuted()) {
            return;
        }
        mAuthDebugCommandRan = true;
        app.markAuthDebugCommandExecuted();

        String deviceId = app.getVeloDeviceId();
        String deviceName = DeviceInfo.getDeviceName();
        String platform = DeviceInfo.getPlatform();
        switch (mode) {
            case "login":
            case "register": {
                String username = getIntent().getStringExtra(EXTRA_AUTH_USERNAME);
                String password = getIntent().getStringExtra(EXTRA_AUTH_PASSWORD);
                if (username == null || password == null) {
                    VeloLog.w(TAG, "[velo.auth] debug " + mode + ": missing credentials");
                    return;
                }
                VeloLog.i(TAG, "[velo.auth] debug " + mode + " user=" + username);
                if ("login".equals(mode)) {
                    mRuntime.login(username, password, deviceId, deviceName, platform);
                } else {
                    mRuntime.register(username, password, deviceId, deviceName, platform);
                }
                break;
            }
            case "logout":
                VeloLog.i(TAG, "[velo.auth] debug logout");
                mRuntime.logout();
                break;
            case "logout_all":
                VeloLog.i(TAG, "[velo.auth] debug logout_all");
                mRuntime.logoutAll();
                break;
            case "restore":
                VeloLog.i(TAG, "[velo.auth] debug restore");
                mRuntime.restoreSession();
                break;
            case "fetch": {
                String url = getIntent().getStringExtra(EXTRA_AUTH_URL);
                if (url == null) {
                    url = "http://127.0.0.1:8787/health";
                }
                VeloLog.i(TAG, "[velo.auth] debug fetch " + url);
                mRuntime.fetch(url);
                break;
            }
            case "sessions":
                VeloLog.i(TAG, "[velo.auth] debug sessions");
                mRuntime.loadSessions();
                break;
            case "revoke": {
                String sessionId = getIntent().getStringExtra(EXTRA_AUTH_SESSION_ID);
                if (sessionId == null) {
                    VeloLog.w(TAG, "[velo.auth] debug revoke: missing session id");
                    return;
                }
                VeloLog.i(TAG, "[velo.auth] debug revoke");
                mRuntime.revokeSession(sessionId);
                break;
            }
            case "change_password": {
                String oldPassword =
                        getIntent().getStringExtra(EXTRA_AUTH_OLD_PASSWORD);
                String newPassword =
                        getIntent().getStringExtra(EXTRA_AUTH_NEW_PASSWORD);
                if (oldPassword == null || newPassword == null) {
                    VeloLog.w(TAG, "[velo.auth] debug change_password: missing fields");
                    return;
                }
                VeloLog.i(TAG, "[velo.auth] debug change_password");
                mRuntime.changePassword(oldPassword, newPassword);
                break;
            }
            case "open_profile":
                selectTab(TAB_PROFILE);
                break;
            case "close_chat":
                closeChat();
                selectTab(TAB_ROOM);
                break;
            case "open_chat": {
                Channel target = null;
                for (ChannelGroup group : mChannelGroups) {
                    if (!group.voiceGroup && !group.channels.isEmpty()) {
                        target = group.channels.get(0);
                        break;
                    }
                }
                requestOpenChannel(target == null ? DEFAULT_TEXT_CHANNEL_ID : target.id);
                break;
            }
            case "open_channel": {
                String channelId = getIntent().getStringExtra(EXTRA_CHANNEL_ID);
                if (channelId == null || channelId.isEmpty()) {
                    VeloLog.w(TAG, "[velo.chat] debug open_channel: missing id");
                    return;
                }
                VeloLog.i(TAG, "[velo.chat] debug open_channel " + channelId);
                requestOpenChannel(channelId);
                break;
            }
            case "create_channel": {
                String name = getIntent().getStringExtra(EXTRA_CHANNEL_NAME);
                String kind = getIntent().getStringExtra(EXTRA_CHANNEL_KIND);
                if (name == null || name.isEmpty()) {
                    VeloLog.w(TAG, "[velo.chat] debug create_channel: missing name");
                    return;
                }
                if (kind == null || kind.isEmpty()) {
                    kind = "text";
                }
                VeloLog.i(TAG, "[velo.chat] debug create_channel " + name + " " + kind);
                mRuntime.createChannel(name, kind);
                break;
            }
            case "upload_file": {
                String path = getIntent().getStringExtra(EXTRA_UPLOAD_PATH);
                String name = getIntent().getStringExtra(EXTRA_UPLOAD_NAME);
                String mime = getIntent().getStringExtra(EXTRA_UPLOAD_MIME);
                String sha256 = getIntent().getStringExtra(EXTRA_UPLOAD_SHA256);
                long size = getIntent().getLongExtra(EXTRA_UPLOAD_SIZE, 0);
                if (path == null || path.isEmpty() || size <= 0) {
                    VeloLog.w(TAG, "[velo.upload] debug upload_file: invalid source");
                    return;
                }
                long uploadId =
                        mRuntime.startUpload(
                                path,
                                name == null ? "" : name,
                                mime == null ? "application/octet-stream" : mime,
                                sha256 == null ? "" : sha256,
                                size);
                VeloLog.i(TAG, "[velo.upload] debug upload_file id=" + uploadId);
                break;
            }
            case "upload_retry": {
                long uploadId = getIntent().getLongExtra(EXTRA_UPLOAD_ID, 0);
                if (uploadId <= 0) {
                    VeloLog.w(TAG, "[velo.upload] debug retry: invalid id");
                    return;
                }
                VeloLog.i(TAG, "[velo.upload] debug retry id=" + uploadId);
                mRuntime.retryUpload(uploadId);
                break;
            }
            case "upload_cancel": {
                long uploadId = getIntent().getLongExtra(EXTRA_UPLOAD_ID, 0);
                if (uploadId <= 0) {
                    VeloLog.w(TAG, "[velo.upload] debug cancel: invalid id");
                    return;
                }
                VeloLog.i(TAG, "[velo.upload] debug cancel id=" + uploadId);
                mRuntime.cancelUpload(uploadId);
                break;
            }
            case "upload_uri": {
                String uri = getIntent().getStringExtra(EXTRA_UPLOAD_URI);
                if (uri == null || uri.isEmpty()) {
                    VeloLog.w(TAG, "[velo.upload] debug upload_uri: missing uri");
                    return;
                }
                long uploadId = mRuntime.startUploadUri(uri);
                VeloLog.i(TAG, "[velo.upload] debug upload_uri id=" + uploadId);
                break;
            }
            case "download_file": {
                String fileId = getIntent().getStringExtra(EXTRA_DOWNLOAD_FILE_ID);
                String url = getIntent().getStringExtra(EXTRA_DOWNLOAD_URL);
                String name = getIntent().getStringExtra(EXTRA_DOWNLOAD_NAME);
                String mime = getIntent().getStringExtra(EXTRA_DOWNLOAD_MIME);
                String kind = getIntent().getStringExtra(EXTRA_DOWNLOAD_KIND);
                String sha256 = getIntent().getStringExtra(EXTRA_DOWNLOAD_SHA256);
                long size = getIntent().getLongExtra(EXTRA_DOWNLOAD_SIZE, 0);
                String path = getIntent().getStringExtra(EXTRA_DOWNLOAD_PATH);
                boolean cache = getIntent().getBooleanExtra(EXTRA_DOWNLOAD_CACHE, false);
                if (fileId == null || fileId.isEmpty() || url == null
                        || url.isEmpty() || path == null || path.isEmpty()
                        || size <= 0) {
                    VeloLog.w(TAG, "[velo.download] debug download_file: invalid request");
                    return;
                }
                long downloadId =
                        mRuntime.startDownload(
                                fileId,
                                url,
                                name == null ? "" : name,
                                mime == null ? "application/octet-stream" : mime,
                                kind == null ? "file" : kind,
                                sha256 == null ? "" : sha256,
                                size,
                                path,
                                cache);
                VeloLog.i(TAG, "[velo.download] debug download_file id=" + downloadId);
                break;
            }
            case "download_cached_file": {
                String fileId = getIntent().getStringExtra(EXTRA_DOWNLOAD_FILE_ID);
                if (fileId == null || fileId.isEmpty()) {
                    VeloLog.w(TAG, "[velo.download] debug cached_file: missing id");
                    return;
                }
                String variant = getIntent().getStringExtra(EXTRA_DOWNLOAD_VARIANT);
                long downloadId = mRuntime.startCachedDownload(
                        fileId, variant == null ? "original" : variant);
                VeloLog.i(TAG, "[velo.download] debug cached_file id=" + downloadId);
                break;
            }
            case "download_retry": {
                long downloadId = getIntent().getLongExtra(EXTRA_DOWNLOAD_ID, 0);
                if (downloadId <= 0) {
                    VeloLog.w(TAG, "[velo.download] debug retry: invalid id");
                    return;
                }
                VeloLog.i(TAG, "[velo.download] debug retry id=" + downloadId);
                mRuntime.retryDownload(downloadId);
                break;
            }
            case "download_cancel": {
                long downloadId = getIntent().getLongExtra(EXTRA_DOWNLOAD_ID, 0);
                if (downloadId <= 0) {
                    VeloLog.w(TAG, "[velo.download] debug cancel: invalid id");
                    return;
                }
                VeloLog.i(TAG, "[velo.download] debug cancel id=" + downloadId);
                mRuntime.cancelDownload(downloadId);
                break;
            }
            case "delete_message": {
                String messageId = getIntent().getStringExtra(EXTRA_MESSAGE_ID);
                if (messageId == null || messageId.isEmpty()) {
                    VeloLog.w(TAG, "[velo.chat] debug delete_message: missing id");
                    return;
                }
                VeloLog.i(TAG, "[velo.chat] debug delete_message " + messageId);
                mRuntime.deleteMessage(messageId);
                break;
            }
            case "chat_send": {
                String body = getIntent().getStringExtra(EXTRA_CHAT_BODY);
                if (body == null || body.isEmpty()) {
                    VeloLog.w(TAG, "[velo.chat] debug chat_send: empty body");
                    return;
                }
                VeloLog.i(TAG, "[velo.chat] debug chat_send");
                mRuntime.sendChatMessage(body);
                break;
            }
            default:
                VeloLog.w(TAG, "[velo.auth] unknown debug mode: " + mode);
                break;
        }
    }

    private boolean isDebuggable() {
        return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    // ---------------------------------------------------------------------
    // 系统栏 / 生命周期
    // ---------------------------------------------------------------------

    private void configureSystemBars() {
        if (Build.VERSION.SDK_INT < 30) {
            return;
        }
        Window window = getWindow();
        window.setDecorFitsSystemWindows(false);

        boolean dark =
                (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                        == Configuration.UI_MODE_NIGHT_YES;
        WindowInsetsController controller = window.getInsetsController();
        if (controller != null) {
            int lightBars =
                    WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                            | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            controller.setSystemBarsAppearance(dark ? 0 : lightBars, lightBars);
        }
    }

    private void applyWindowInsets(View root) {
        if (Build.VERSION.SDK_INT < 30) {
            return;
        }
        root.setOnApplyWindowInsetsListener(
                (v, insets) -> {
                    Insets bars =
                            insets.getInsets(
                                    WindowInsets.Type.systemBars()
                                            | WindowInsets.Type.displayCutout()
                                            | WindowInsets.Type.ime());
                    v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                    return insets;
                });
        root.requestApplyInsets();
    }

    @CalledByNative
    private void onWebContentsReady(WebContents webContents) {
        // 产品 UI 目前不展示网页；保留回调以满足 native 侧签名。
        VeloLog.i(TAG, "[velo.chromium] onWebContentsReady (UI unused) " + webContents);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (mRuntime != null) {
            mRuntime.onAppForeground();
        }
    }

    @Override
    protected void onDestroy() {
        VeloApplication app = (VeloApplication) getApplication();
        if (mRuntimeReadyCallback != null) {
            app.removeRuntimeReadyCallback(mRuntimeReadyCallback);
            mRuntimeReadyCallback = null;
        }
        app.removeEventListener(this);
        mRuntime = null;
        super.onDestroy();
    }

    private void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

    private static FrameLayout.LayoutParams matchParent() {
        return new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT);
    }

    private static LinearLayout.LayoutParams matchWidthWrap() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private static LinearLayout.LayoutParams matchWidthHeight(int height) {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, height);
    }

    private static LinearLayout.LayoutParams matchWidthWrapWithTop(int topMargin) {
        LinearLayout.LayoutParams params = matchWidthWrap();
        params.topMargin = topMargin;
        return params;
    }

    private static LinearLayout.LayoutParams wrapWithTop(int topMargin) {
        LinearLayout.LayoutParams params =
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT);
        params.topMargin = topMargin;
        params.gravity = Gravity.CENTER_HORIZONTAL;
        return params;
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }

    @NativeMethods
    interface Natives {
        void createWebContents(VeloActivity activity);

        void loadUrl(VeloActivity activity, String url);
    }
}
