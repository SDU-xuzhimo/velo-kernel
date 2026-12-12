// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.ImageDecoder;
import android.graphics.Typeface;
import android.graphics.drawable.AnimatedImageDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;
import android.text.Editable;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ScrollView;
import android.widget.TextView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.FileProvider;
import androidx.core.graphics.drawable.RoundedBitmapDrawable;
import androidx.core.graphics.drawable.RoundedBitmapDrawableFactory;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsAnimationCompat;
import androidx.core.view.WindowInsetsCompat;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.NewPageActivity;
import org.chromium.velo.ui.SessionExitState;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.InputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Calendar;
import java.util.Collections;
import java.util.Comparator;
import java.util.Date;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** 文字频道聊天页。通过 Runtime 打开频道、收历史、发消息和附件。 */
public class TextChannelFragment extends BaseFragment {
    private static final String TAG = "Velo";

    public static final String ARG_CHANNEL_ID = "velo.text.channel_id";
    public static final String ARG_CHANNEL_NAME = "velo.text.channel_name";

    private static final int MAX_BUBBLE_WIDTH_DP = 252;
    private static final int ATTACHMENT_CARD_WIDTH_DP = 236;
    private static final int EMOJI_PANEL_HEIGHT_DP = 320;
    private static final String LOCAL_ATTACHMENT_PREFS = "velo_local_attachments";

    private final List<Message> mMessages = new ArrayList<>();
    private final Map<String, Message> mMessageById = new HashMap<>();
    private final Map<Long, Message> mMessageBySeq = new HashMap<>();
    private final Map<String, List<ImageView>> mThumbViews = new HashMap<>();
    private final Map<String, String> mThumbPaths = new HashMap<>();
    private final Set<String> mThumbRequested = new HashSet<>();
    private final Set<String> mThumbLoading = new HashSet<>();
    private final Map<String, List<TextView>> mAvatarViews = new HashMap<>();
    private final Map<String, String> mAvatarPaths = new HashMap<>();
    private final Set<String> mAvatarRequested = new HashSet<>();
    private final Set<String> mAvatarLoading = new HashSet<>();
    private final Set<String> mStickerFileIds = new HashSet<>();
    private final Map<Long, DownloadTask> mDownloads = new HashMap<>();
    private final ExecutorService mImageExecutor = Executors.newFixedThreadPool(3);
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());

    private ActivityResultLauncher<String[]> mFilePicker;

    private String mChannelId = "";
    private String mChannelName = "";

    private ScrollView mScroll;
    private LinearLayout mMessagesView;
    private EditText mInput;
    private ImageView mSend;
    private ImageView mAttach;
    private TextView mUploadStatus;
    private EmojiPanelView mEmojiPanel;
    private View mRootView;
    private boolean mEmojiPanelVisible;
    private int mEmojiPanelContentHeight;

    private PendingUpload mPendingUpload;
    private boolean mLoading = true;
    private boolean mLoadingOlder;
    private boolean mHasOlder;
    private boolean mRedirecting;
    private boolean mDebugMessageSent;
    private boolean mMessagesDirty;
    private boolean mRenderScheduled;
    private boolean mRenderScrollToBottom;
    private long mMaxServerSeq;

    @Override
    public void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Bundle args = getArguments();
        if (args != null) {
            mChannelId = args.getString(ARG_CHANNEL_ID, "");
            mChannelName = args.getString(ARG_CHANNEL_NAME, "");
        }
        mFilePicker =
                registerForActivityResult(
                        new ActivityResultContracts.OpenDocument(),
                        uri -> {
                            if (uri != null) {
                                uploadAttachment(uri);
                            }
                        });
    }

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_text_channel;
    }

    @Override
    protected void initView(@NonNull View root) {
        if (TextUtils.isEmpty(mChannelId)) {
            toast("频道不存在");
            requireActivity().finish();
            return;
        }

        TextView title = root.findViewById(R.id.text_channel_title);
        title.setText(TextUtils.isEmpty(mChannelName) ? "文字频道" : mChannelName);

        mScroll = root.findViewById(R.id.text_channel_scroll);
        mMessagesView = root.findViewById(R.id.text_channel_messages);
        mInput = root.findViewById(R.id.text_channel_input);
        mSend = root.findViewById(R.id.text_channel_send);
        mAttach = root.findViewById(R.id.text_channel_attach);
        mUploadStatus = root.findViewById(R.id.text_channel_upload_status);
        mRootView = root;
        mEmojiPanel = root.findViewById(R.id.text_channel_emoji_panel);

        // 用户触摸/拖动消息列表时收起键盘和表情面板，给翻消息留出完整高度。
        mScroll.setOnTouchListener(
                (v, event) -> {
                    if (event.getAction() == MotionEvent.ACTION_DOWN) {
                        dismissInputSurfaces();
                    }
                    return false;
                });
        mScroll.setOnScrollChangeListener(
                (v, scrollX, scrollY, oldScrollX, oldScrollY) -> {
                    if (scrollY != oldScrollY && v.isPressed()) {
                        dismissInputSurfaces();
                    }
                });

        root.findViewById(R.id.text_channel_back)
                .setOnClickListener(v -> requireActivity().finish());
        root.findViewById(R.id.text_channel_more).setOnClickListener(v -> showMoreMenu());
        root.findViewById(R.id.text_channel_emoji)
                .setOnClickListener(v -> toggleEmojiPanel());
        mAttach.setOnClickListener(v -> showAttachMenu());
        mSend.setOnClickListener(v -> sendMessage());
        mInput.setOnFocusChangeListener(
                (v, hasFocus) -> {
                    if (hasFocus) {
                        hideEmojiPanel();
                    }
                });
        mInput.setOnClickListener(v -> hideEmojiPanel());
        mInput.setOnTouchListener(
                (v, event) -> {
                    if (mEmojiPanelVisible && event.getAction() == MotionEvent.ACTION_DOWN) {
                        hideEmojiPanel();
                        v.post(
                                () -> {
                                    v.requestFocus();
                                    showKeyboard();
                                });
                    }
                    return false;
                });

        setupEmojiPanel();

        mInput.addTextChangedListener(
                new TextWatcher() {
                    @Override
                    public void beforeTextChanged(
                            CharSequence s, int start, int count, int after) {}

                    @Override
                    public void onTextChanged(CharSequence s, int start, int before, int count) {}

                    @Override
                    public void afterTextChanged(Editable s) {
                        updateSendState();
                    }
                });
        mInput.setOnEditorActionListener(
                (v, actionId, event) -> {
                    if (actionId == EditorInfo.IME_ACTION_SEND) {
                        sendMessage();
                        return true;
                    }
                    return false;
                });

        setupInsets(root);
        refreshEmojiPanelData();
        updateSendState();
        renderMessages(false);
    }

    @Override
    public void onStart() {
        super.onStart();
        if ("logged_out".equals(currentAuthState())) {
            scheduleRedirectToLogin();
            return;
        }
        openChannel();
        refreshEmojiPanelData();
    }

    @Override
    public void onDestroy() {
        VeloRuntime runtime = runtime();
        if (runtime != null
                && getActivity() != null
                && !getActivity().isChangingConfigurations()) {
            runtime.closeChannel(mChannelId);
        }
        mImageExecutor.shutdownNow();
        if (mRootView != null) {
            ViewCompat.setWindowInsetsAnimationCallback(mRootView, null);
        }
        super.onDestroy();
    }

    private void openChannel() {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            runWhenRuntimeReady(this::openChannel);
            return;
        }
        runtime.openChannel(mChannelId);
    }

    private void setupInsets(View root) {
        ViewCompat.setOnApplyWindowInsetsListener(
                root,
                (view, insets) -> {
                    applyBottomInset(insets);
                    return insets;
                });
        // 键盘/表情面板切换时逐帧更新底部占位，避免跳变。
        ViewCompat.setWindowInsetsAnimationCallback(
                root,
                new WindowInsetsAnimationCompat.Callback(
                        WindowInsetsAnimationCompat.Callback
                                .DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
                    @NonNull
                    @Override
                    public WindowInsetsCompat onProgress(
                            @NonNull WindowInsetsCompat insets,
                            @NonNull List<WindowInsetsAnimationCompat> runningAnimations) {
                        applyBottomInset(insets);
                        return insets;
                    }
                });
        ViewCompat.requestApplyInsets(root);
    }

    private void applyBottomInset(WindowInsetsCompat insets) {
        if (mRootView == null) {
            return;
        }
        androidx.core.graphics.Insets bars =
                insets.getInsets(WindowInsetsCompat.Type.systemBars());
        androidx.core.graphics.Insets ime =
                insets.getInsets(WindowInsetsCompat.Type.ime());
        boolean imeShown =
                insets.isVisible(WindowInsetsCompat.Type.ime()) || ime.bottom > bars.bottom;

        int bottom = imeShown ? Math.max(0, ime.bottom - bars.bottom) : 0;
        if (mEmojiPanelVisible && mEmojiPanel != null) {
            // 表情面板本身是根布局的子 View，会自然把输入框顶上去；
            // 这里只保留键盘占位，不能再按面板高度加 padding，否则底部会空一条。
            int content = mEmojiPanelContentHeight;
            if (content <= 0) {
                content = dp(EMOJI_PANEL_HEIGHT_DP);
            }
            mEmojiPanelContentHeight = content;
            ViewGroup.LayoutParams params = mEmojiPanel.getLayoutParams();
            if (params.height != content) {
                params.height = content;
                mEmojiPanel.setLayoutParams(params);
            }
            mEmojiPanel.setVisibility(View.VISIBLE);
        } else {
            if (mEmojiPanel != null) {
                mEmojiPanel.setVisibility(View.GONE);
            }
        }

        if (mRootView.getPaddingBottom() != bottom) {
            mRootView.setPadding(0, 0, 0, bottom);
            if (mScroll != null) {
                mScroll.post(this::scrollToBottomIfAtBottom);
            }
        }
    }

    private boolean isNearBottom() {
        if (mScroll == null) {
            return true;
        }
        View child = mScroll.getChildAt(0);
        if (child == null) {
            return true;
        }
        int distance =
                child.getBottom() - (mScroll.getHeight() + mScroll.getScrollY());
        return distance <= dp(48);
    }

    private void scrollToBottomIfAtBottom() {
        if (isNearBottom()) {
            scrollToBottom();
        }
    }

    private void toggleEmojiPanel() {
        if (mEmojiPanelVisible) {
            hideEmojiPanel();
        } else {
            showEmojiPanel();
        }
    }

    private void showEmojiPanel() {
        if (mEmojiPanel == null || mRootView == null) {
            return;
        }
        // 先让输入框彻底失去焦点，再收键盘，避免键盘立刻弹回。
        mInput.setFocusableInTouchMode(false);
        mInput.setFocusable(false);
        mInput.clearFocus();
        hideKeyboard();
        mEmojiPanelContentHeight = dp(EMOJI_PANEL_HEIGHT_DP);
        mEmojiPanelVisible = true;
        refreshEmojiPanelData();
        ViewCompat.requestApplyInsets(mRootView);
        if (mScroll != null) {
            mScroll.post(this::scrollToBottomIfAtBottom);
        }
    }

    private void hideEmojiPanel() {
        if (!mEmojiPanelVisible) {
            return;
        }
        mEmojiPanelVisible = false;
        if (mInput != null) {
            mInput.setFocusableInTouchMode(true);
            mInput.setFocusable(true);
        }
        if (mEmojiPanel != null) {
            mEmojiPanel.setVisibility(View.GONE);
        }
        if (mRootView != null) {
            ViewCompat.requestApplyInsets(mRootView);
        }
    }

    /** 用户开始浏览消息时收起输入法/表情面板，让消息区域占满屏幕。 */
    private void dismissInputSurfaces() {
        if (mEmojiPanelVisible) {
            hideEmojiPanel();
        }
        if (mInput != null) {
            mInput.clearFocus();
        }
        hideKeyboard();
    }

    private void hideKeyboard() {
        if (mInput == null) {
            return;
        }
        InputMethodManager imm =
                (InputMethodManager)
                        requireContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            imm.hideSoftInputFromWindow(mInput.getWindowToken(), 0);
        }
    }

    private void showKeyboard() {
        if (mInput == null) {
            return;
        }
        mInput.requestFocus();
        InputMethodManager imm =
                (InputMethodManager)
                        requireContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            imm.showSoftInput(mInput, InputMethodManager.SHOW_IMPLICIT);
        }
    }

    private void setupEmojiPanel() {
        if (mEmojiPanel == null) {
            return;
        }
        mEmojiPanel.setListener(
                new EmojiPanelView.Listener() {
                    @Override
                    public void onEmojiSelected(EmojiPanelView.EmojiItem item) {
                        insertEmojiToken(item);
                    }

                    @Override
                    public void onStickerSelected(EmojiPanelView.Sticker sticker) {
                        sendSticker(sticker);
                    }

                    @Override
                    public void onStickerLongPressed(EmojiPanelView.Sticker sticker) {
                        VeloRuntime runtime = runtime();
                        if (runtime != null) {
                            runtime.removeSticker(sticker.fileId);
                            toast("已取消收藏");
                        }
                    }

                    @Override
                    public void loadStickerImage(
                            ImageView view, EmojiPanelView.Sticker sticker) {
                        Attachment attachment = new Attachment();
                        attachment.fileId = sticker.fileId;
                        attachment.kind = "image";
                        attachment.name = sticker.name;
                        attachment.mime = sticker.mime;
                        attachment.sizeBytes = sticker.sizeBytes;
                        attachment.sticker = true;
                        bindImage(view, attachment);
                    }
                });
    }

    private void refreshEmojiPanelData() {
        if (mEmojiPanel == null) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            runWhenRuntimeReady(this::refreshEmojiPanelData);
            return;
        }
        mEmojiPanel.setCatalogJson(runtime.getEmojiCatalogJson());
        List<EmojiPanelView.Sticker> stickers = new ArrayList<>();
        mStickerFileIds.clear();
        try {
            JSONObject root = new JSONObject(runtime.getStickersJson());
            JSONArray array = root.optJSONArray("stickers");
            if (array != null) {
                for (int i = 0; i < array.length(); i++) {
                    JSONObject source = array.optJSONObject(i);
                    if (source == null) {
                        continue;
                    }
                    EmojiPanelView.Sticker sticker = new EmojiPanelView.Sticker();
                    sticker.fileId = source.optString("file_id", "");
                    sticker.name = source.optString("name", "");
                    sticker.mime = source.optString("mime", "");
                    sticker.sizeBytes = (long) source.optDouble("size_bytes", 0);
                    if (!TextUtils.isEmpty(sticker.fileId)) {
                        stickers.add(sticker);
                        mStickerFileIds.add(sticker.fileId);
                    }
                }
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad stickers payload");
        }
        mEmojiPanel.setStickers(stickers);
    }

    private void insertEmojiToken(EmojiPanelView.EmojiItem item) {
        VeloRuntime runtime = runtime();
        if (runtime == null || mInput == null) {
            return;
        }
        String token = runtime.getEmojiToken(item.packId, item.itemId);
        if (TextUtils.isEmpty(token) || TextUtils.isEmpty(item.text)) {
            return;
        }
        SpannableString display = new SpannableString(item.text);
        display.setSpan(
                new EmojiSpan(token, item.text),
                0,
                item.text.length(),
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        int start = Math.max(mInput.getSelectionStart(), 0);
        mInput.getText().insert(start, display);
        mInput.setSelection(start + display.length());
        updateSendState();
    }

    private String buildMessageBody() {
        if (mInput == null) {
            return "";
        }
        Editable editable = mInput.getText();
        EmojiSpan[] spans = editable.getSpans(0, editable.length(), EmojiSpan.class);
        if (spans.length == 0) {
            return editable.toString().trim();
        }
        Arrays.sort(spans, (a, b) -> editable.getSpanStart(a) - editable.getSpanStart(b));
        StringBuilder out = new StringBuilder();
        int cursor = 0;
        for (EmojiSpan span : spans) {
            int start = editable.getSpanStart(span);
            int end = editable.getSpanEnd(span);
            if (start < cursor || end <= start) {
                continue;
            }
            out.append(editable.subSequence(cursor, start));
            out.append(span.token());
            cursor = end;
        }
        out.append(editable.subSequence(cursor, editable.length()));
        return out.toString().trim();
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
            case "chat.message.added":
            case "chat.message.updated":
                handleMessage(payload);
                break;
            case "chat.message.deleted":
                handleMessageDeleted(payload);
                break;
            case "chat.sender.updated":
                handleSenderUpdated(payload);
                break;
            case "stickers.updated":
                refreshEmojiPanelData();
                break;
            case "chat.history.loaded":
                if (matchesChannel(payload)) {
                    mLoading = false;
                    mLoadingOlder = false;
                    try {
                        mHasOlder =
                                new JSONObject(payload).optBoolean("has_older", false);
                    } catch (JSONException e) {
                        VeloLog.w(TAG, "[velo.ui] bad chat.history.loaded payload");
                    }
                    renderMessages(false);
                }
                break;
            case "chat.channel.opened":
                handleChannelOpened(payload);
                break;
            case "chat.channel.closed":
                if (matchesChannel(payload)) {
                    requireActivity().finish();
                }
                break;
            case "chat.error":
                if (matchesChannelOrGlobal(payload)) {
                    toast(chatErrorMessage(payload));
                }
                break;
            case "upload.progress":
                handleUploadProgress(payload);
                break;
            case "upload.completed":
                handleUploadCompleted(payload);
                break;
            case "upload.retrying":
                if (isPendingUploadEvent(payload)) {
                    showUploadStatus("网络波动，正在重试…");
                }
                break;
            case "upload.failed":
                handleUploadFailed(payload);
                break;
            case "download.progress":
                handleDownloadProgress(payload);
                break;
            case "download.completed":
                handleDownloadCompleted(payload);
                break;
            case "download.failed":
                handleDownloadFailed(payload);
                break;
            case "signaling.state":
                handleSignalingState(payload);
                break;
            case "auth.error":
                if ("session_invalid".equals(errorCode(payload))) {
                    SessionExitState.markExpired();
                }
                break;
            case "auth.state":
                if ("logged_out".equals(stateFromPayload(payload))) {
                    scheduleRedirectToLogin();
                }
                break;
            default:
                break;
        }
    }

    private void handleChannelOpened(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject channel = new JSONObject(payload).optJSONObject("channel");
            if (channel == null) {
                return;
            }
            String id = channel.optString("id", "");
            if (!mChannelId.equals(id)) {
                return;
            }
            String name = channel.optString("name", "");
            if (!name.isEmpty()) {
                mChannelName = name;
                TextView title = getView() == null ? null : getView().findViewById(R.id.text_channel_title);
                if (title != null) {
                    title.setText(name);
                }
            }
            mLoading = false;
            renderMessages(false);
            maybeSendDebugMessage();
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad chat.channel.opened payload");
        }
    }

    /** adb 调试入口：--es velo_send_text "hello"。 */
    private void maybeSendDebugMessage() {
        if (mDebugMessageSent || getActivity() == null) {
            return;
        }
        Bundle args = getArguments();
        String text = args == null ? null : args.getString("velo_send_text");
        if (TextUtils.isEmpty(text)) {
            text = getActivity().getIntent().getStringExtra("velo_send_text");
        }
        if (TextUtils.isEmpty(text)) {
            return;
        }
        mDebugMessageSent = true;
        VeloRuntime runtime = runtime();
        if (runtime != null) {
            runtime.sendChatMessage(text);
        }
    }

    private void handleMessage(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject messageJson = new JSONObject(payload).optJSONObject("message");
            if (messageJson == null) {
                return;
            }
            Message message = parseMessage(messageJson);
            if (message == null || !mChannelId.equals(message.channelId)) {
                return;
            }
            boolean newest = message.serverSeq == 0 || message.serverSeq >= mMaxServerSeq;
            boolean added = upsertMessage(message);
            mLoading = false;
            renderMessages(added && newest);
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad chat.message payload");
        }
    }

    private void handleMessageDeleted(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            if (!mChannelId.equals(root.optString("channel_id", ""))) {
                return;
            }
            String messageId = root.optString("message_id", "");
            Message removed = mMessageById.remove(messageId);
            if (removed != null) {
                mMessages.remove(removed);
                if (removed.serverSeq > 0) {
                    mMessageBySeq.remove(removed.serverSeq);
                }
                rebuildMessageIndexes();
                mMessagesDirty = false;
            }
            renderMessages(false);
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad chat.message.deleted payload");
        }
    }

    private void handleSenderUpdated(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject json = new JSONObject(payload);
            String userId = json.optString("user_id", "");
            String displayName = json.optString("display_name", "");
            String avatarFileId = json.optString("avatar_file_id", "");
            if (userId.isEmpty()) {
                return;
            }
            boolean changed = false;
            for (Message message : mMessages) {
                if (!userId.equals(message.senderId)) {
                    continue;
                }
                if (!displayName.equals(message.senderName)
                        || !avatarFileId.equals(message.senderAvatarFileId)) {
                    message.senderName = displayName;
                    message.senderAvatarFileId = avatarFileId;
                    changed = true;
                }
            }
            if (changed) {
                renderMessages(false);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad chat.sender.updated payload");
        }
    }

    private boolean upsertMessage(Message message) {
        Message existing = mMessageById.get(message.id);
        if (existing != null) {
            if (existing.serverSeq > 0 && existing.serverSeq != message.serverSeq) {
                mMessageBySeq.remove(existing.serverSeq);
            }
            int index = mMessages.indexOf(existing);
            if (index >= 0) {
                mMessages.set(index, message);
            } else {
                mMessages.add(message);
            }
            mMessageById.put(message.id, message);
            if (message.serverSeq > 0) {
                mMessageBySeq.put(message.serverSeq, message);
                mMaxServerSeq = Math.max(mMaxServerSeq, message.serverSeq);
            }
            mMessagesDirty = true;
            return false;
        }
        mMessages.add(message);
        mMessageById.put(message.id, message);
        if (message.serverSeq > 0) {
            mMessageBySeq.put(message.serverSeq, message);
            mMaxServerSeq = Math.max(mMaxServerSeq, message.serverSeq);
        }
        mMessagesDirty = true;
        return true;
    }

    private void sortMessages() {
        if (!mMessagesDirty) {
            return;
        }
        Collections.sort(
                mMessages,
                Comparator.comparingLong((Message m) -> m.createdAtMs)
                        .thenComparingLong(m -> m.serverSeq));
        rebuildMessageIndexes();
        mMessagesDirty = false;
    }

    private void rebuildMessageIndexes() {
        mMessageById.clear();
        mMessageBySeq.clear();
        mMaxServerSeq = 0;
        for (Message message : mMessages) {
            if (!message.id.isEmpty()) {
                mMessageById.put(message.id, message);
            }
            if (message.serverSeq > 0) {
                mMessageBySeq.put(message.serverSeq, message);
                mMaxServerSeq = Math.max(mMaxServerSeq, message.serverSeq);
            }
        }
    }

    @Nullable
    private Message parseMessage(JSONObject json) {
        Message message = new Message();
        message.id = json.optString("id", "");
        if (message.id.isEmpty()) {
            return null;
        }
        message.channelId = json.optString("channel_id", "");
        message.senderId = json.optString("sender_id", "");
        message.senderName = json.optString("sender_name", "");
        message.senderAvatarFileId = json.optString("sender_avatar_file_id", "");
        message.body = json.optString("body", "");
        VeloRuntime runtime = runtime();
        message.displayBody =
                runtime == null ? message.body : runtime.getEmojiDisplayText(message.body);
        message.status = json.optString("status", "sent");
        message.createdAtMs = (long) json.optDouble("created_at_ms", 0);
        message.serverSeq = (long) json.optDouble("server_seq", 0);
        JSONArray attachments = json.optJSONArray("attachments");
        if (attachments != null) {
            for (int i = 0; i < attachments.length(); i++) {
                JSONObject source = attachments.optJSONObject(i);
                if (source != null) {
                    Attachment attachment = parseAttachment(source);
                    if (!attachment.fileId.isEmpty()) {
                        message.attachments.add(attachment);
                    }
                }
            }
        }
        return message;
    }

    private static Attachment parseAttachment(JSONObject json) {
        Attachment attachment = new Attachment();
        attachment.fileId = json.optString("file_id", "");
        attachment.kind = json.optString("kind", "file");
        attachment.name = json.optString("name", "");
        attachment.mime = json.optString("mime", "");
        attachment.sizeBytes = (long) json.optDouble("size", 0);
        attachment.sticker = json.optBoolean("sticker", false);
        return attachment;
    }

    private void renderMessages(boolean scrollToBottom) {
        if (mMessagesView == null) {
            return;
        }
        mRenderScrollToBottom |= scrollToBottom;
        if (mRenderScheduled) {
            return;
        }
        mRenderScheduled = true;
        mMessagesView.post(
                () -> {
                    mRenderScheduled = false;
                    boolean scroll = mRenderScrollToBottom;
                    mRenderScrollToBottom = false;
                    renderMessagesNow(scroll);
                });
    }

    private void renderMessagesNow(boolean scrollToBottom) {
        if (!isAdded() || mMessagesView == null) {
            return;
        }
        sortMessages();
        int previousScrollY = mScroll == null ? 0 : mScroll.getScrollY();
        mMessagesView.removeAllViews();
        mThumbViews.clear();
        mAvatarViews.clear();

        if (!mMessages.isEmpty() && mHasOlder) {
            TextView loadMore = new TextView(requireContext());
            loadMore.setText(
                    mLoadingOlder ? "正在加载更早的消息…" : "加载更早的消息");
            loadMore.setTextColor(requireContext().getColor(R.color.sk_primary));
            loadMore.setTextSize(11);
            loadMore.setGravity(Gravity.CENTER);
            loadMore.setPadding(0, dp(8), 0, dp(8));
            loadMore.setClickable(true);
            loadMore.setFocusable(true);
            loadMore.setOnClickListener(v -> loadOlderMessages());
            mMessagesView.addView(
                    loadMore,
                    new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.WRAP_CONTENT));
        }

        if (mMessages.isEmpty()) {
            TextView empty = new TextView(requireContext());
            empty.setText(mLoading ? "正在加载消息…" : "还没有消息，来打个招呼吧");
            empty.setTextColor(requireContext().getColor(R.color.sk_muted));
            empty.setTextSize(12);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(40), 0, dp(40));
            mMessagesView.addView(
                    empty,
                    new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.WRAP_CONTENT));
            return;
        }

        String lastDay = "";
        for (Message message : mMessages) {
            String day = dayKey(message.createdAtMs);
            if (!day.equals(lastDay)) {
                mMessagesView.addView(buildDateDivider(dateLabel(message.createdAtMs)));
                lastDay = day;
            }
            mMessagesView.addView(buildMessageRow(message));
        }

        if (scrollToBottom) {
            scrollToBottom();
        } else if (previousScrollY > 0) {
            mScroll.post(() -> mScroll.scrollTo(0, previousScrollY));
        }
    }

    private View buildMessageRow(Message message) {
        boolean mine = isMine(message);
        LinearLayout row = new LinearLayout(requireContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(mine ? Gravity.END : Gravity.START);
        row.setPadding(0, dp(5), 0, dp(5));

        LinearLayout column = new LinearLayout(requireContext());
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(mine ? Gravity.END : Gravity.START);

        if (!message.senderName.isEmpty()) {
            TextView name = new TextView(requireContext());
            name.setText(message.senderName);
            name.setTextColor(requireContext().getColor(R.color.sk_muted));
            name.setTextSize(10);
            name.setTypeface(null, Typeface.BOLD);
            name.setGravity(mine ? Gravity.END : Gravity.START);
            name.setPadding(dp(4), 0, dp(4), dp(3));
            column.addView(name);
        }

        if (!TextUtils.isEmpty(message.body)) {
            column.addView(buildTextBubble(message, mine));
        }
        for (Attachment attachment : message.attachments) {
            if (attachment.sticker) {
                column.addView(buildStickerView(attachment));
            } else {
                column.addView(buildAttachmentCard(attachment));
            }
        }

        LinearLayout meta = new LinearLayout(requireContext());
        meta.setOrientation(LinearLayout.HORIZONTAL);
        meta.setGravity(Gravity.CENTER_VERTICAL);
        meta.setPadding(dp(4), dp(3), dp(4), 0);

        TextView time = new TextView(requireContext());
        time.setText(formatTime(message.createdAtMs));
        time.setTextColor(requireContext().getColor(R.color.sk_muted_light));
        time.setTextSize(9);
        meta.addView(time);

        if (mine) {
            TextView status = new TextView(requireContext());
            status.setTextSize(9);
            status.setPadding(dp(6), 0, 0, 0);
            if ("pending".equals(message.status)) {
                status.setText("发送中…");
                status.setTextColor(requireContext().getColor(R.color.sk_muted));
            } else if ("failed".equals(message.status)) {
                status.setText("发送失败");
                status.setTextColor(requireContext().getColor(R.color.sk_danger));
            } else {
                status.setVisibility(View.GONE);
            }
            meta.addView(status);
        }
        column.addView(meta);
        if (mine) {
            row.addView(column);
            row.addView(buildAvatar(message, /* mine= */ true));
        } else {
            row.addView(buildAvatar(message, /* mine= */ false));
            row.addView(column);
        }
        return row;
    }

    private View buildAvatar(Message message, boolean mine) {
        TextView avatar = new TextView(requireContext());
        int size = dp(32);
        LinearLayout.LayoutParams params =
                new LinearLayout.LayoutParams(size, size);
        params.gravity = Gravity.TOP;
        params.topMargin = dp(2);
        if (mine) {
            params.leftMargin = dp(8);
        } else {
            params.rightMargin = dp(8);
        }
        avatar.setLayoutParams(params);
        avatar.setGravity(Gravity.CENTER);
        avatar.setText(initialOf(message.senderName, message.senderId));
        avatar.setTextColor(Color.WHITE);
        avatar.setTextSize(11);
        avatar.setTypeface(null, Typeface.BOLD);
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.OVAL);
        background.setColor(avatarColor(message.senderId));
        avatar.setBackground(background);

        if (!TextUtils.isEmpty(message.senderAvatarFileId)) {
            mAvatarViews
                    .computeIfAbsent(message.senderAvatarFileId, key -> new ArrayList<>())
                    .add(avatar);
            Bitmap cached = AvatarCache.get(message.senderAvatarFileId);
            if (cached != null) {
                // Fragment 重建后直接复用进程级 Bitmap，不下载、不 decode。
                applyAvatarBitmap(avatar, cached);
            } else {
                String path = mAvatarPaths.get(message.senderAvatarFileId);
                if (path != null) {
                    loadAvatarBitmap(message.senderAvatarFileId, path);
                } else {
                    requestAvatar(message.senderAvatarFileId);
                }
            }
        }
        return avatar;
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
        mDownloads.put(downloadId, new DownloadTask(fileId, null, DownloadPurpose.AVATAR));
    }

    private void loadAvatarBitmap(String fileId, String path) {
        Bitmap cached = AvatarCache.get(fileId);
        if (cached != null) {
            applyAvatarToViews(fileId, cached);
            return;
        }
        // 同一头像可能被多条消息引用；只允许一个 decode 任务在飞。
        if (!mAvatarLoading.add(fileId)) {
            return;
        }
        Context context = getContext();
        if (context == null) {
            mAvatarLoading.remove(fileId);
            return;
        }
        mImageExecutor.execute(
                () -> {
                    Bitmap bitmap = decodeSampled(path, 96);
                    mMainHandler.post(
                            () -> {
                                mAvatarLoading.remove(fileId);
                                if (bitmap == null) {
                                    return;
                                }
                                AvatarCache.put(fileId, bitmap);
                                applyAvatarToViews(fileId, bitmap);
                            });
                });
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
            if (view.getParent() == null) {
                continue;
            }
            applyAvatarBitmap(view, bitmap);
        }
    }

    private void applyAvatarBitmap(TextView view, Bitmap bitmap) {
        Context context = getContext();
        if (context == null || bitmap == null || bitmap.isRecycled()) {
            return;
        }
        RoundedBitmapDrawable drawable =
                RoundedBitmapDrawableFactory.create(context.getResources(), bitmap);
        drawable.setCircular(true);
        view.setText("");
        view.setBackground(drawable);
    }

    private View buildStickerView(Attachment attachment) {
        ImageView image = new ImageView(requireContext());
        int size = dp(120);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(size, size);
        params.topMargin = dp(4);
        params.bottomMargin = dp(2);
        image.setLayoutParams(params);
        image.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        image.setContentDescription("表情");
        bindImage(image, attachment);
        image.setOnLongClickListener(
                v -> {
                    showFavoriteDialog(attachment);
                    return true;
                });
        return image;
    }

    private View buildTextBubble(Message message, boolean mine) {
        TextView bubble = new TextView(requireContext());
        bubble.setText(message.displayBody);
        bubble.setTextColor(
                mine ? Color.WHITE : requireContext().getColor(R.color.sk_ink));
        bubble.setTextSize(14);
        bubble.setLineSpacing(dp(2), 1f);
        bubble.setPadding(dp(12), dp(9), dp(12), dp(9));
        bubble.setMaxWidth(dp(MAX_BUBBLE_WIDTH_DP));
        bubble.setTextIsSelectable(true);
        GradientDrawable background = new GradientDrawable();
        background.setColor(mine ? 0xFF4F5BD5 : 0xFFFFFFFF);
        background.setCornerRadius(dp(16));
        bubble.setBackground(background);
        bubble.setElevation(dp(1));
        return bubble;
    }

    private View buildAttachmentCard(Attachment attachment) {
        LinearLayout card = new LinearLayout(requireContext());
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(6), dp(6), dp(6), dp(6));
        GradientDrawable background = new GradientDrawable();
        background.setColor(Color.WHITE);
        background.setCornerRadius(dp(16));
        card.setBackground(background);
        card.setElevation(dp(1));

        LinearLayout.LayoutParams cardParams =
                new LinearLayout.LayoutParams(
                        dp(ATTACHMENT_CARD_WIDTH_DP), ViewGroup.LayoutParams.WRAP_CONTENT);
        cardParams.topMargin = dp(4);
        cardParams.bottomMargin = dp(2);
        card.setLayoutParams(cardParams);

        if ("image".equals(attachment.kind)) {
            FrameLayout imageFrame = new FrameLayout(requireContext());
            imageFrame.setLayoutParams(
                    new LinearLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT, dp(150)));
            imageFrame.setBackgroundResource(R.drawable.bg_image_placeholder);

            ImageView image = new ImageView(requireContext());
            image.setLayoutParams(
                    new FrameLayout.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            ViewGroup.LayoutParams.MATCH_PARENT));
            image.setScaleType(ImageView.ScaleType.CENTER_CROP);
            image.setBackgroundResource(R.drawable.bg_image_placeholder);
            image.setClipToOutline(true);
            imageFrame.addView(image);
            card.addView(imageFrame);
            bindImage(image, attachment);

            TextView caption = new TextView(requireContext());
            caption.setText(attachmentLabel(attachment));
            caption.setTextColor(requireContext().getColor(R.color.sk_muted));
            caption.setTextSize(9);
            caption.setSingleLine(true);
            caption.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            caption.setPadding(dp(6), dp(6), dp(6), dp(2));
            card.addView(caption);
        } else {
            LinearLayout row = new LinearLayout(requireContext());
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(dp(6), dp(6), dp(6), dp(6));

            FrameLayout iconBox = new FrameLayout(requireContext());
            LinearLayout.LayoutParams iconParams = new LinearLayout.LayoutParams(dp(38), dp(38));
            iconBox.setLayoutParams(iconParams);
            iconBox.setBackgroundResource(R.drawable.bg_chip);

            ImageView icon = new ImageView(requireContext());
            icon.setLayoutParams(
                    new FrameLayout.LayoutParams(dp(20), dp(20), Gravity.CENTER));
            icon.setImageResource(R.drawable.ic_file);
            icon.setImageTintList(
                    ColorStateList.valueOf(requireContext().getColor(R.color.sk_primary)));
            iconBox.addView(icon);
            row.addView(iconBox);

            LinearLayout info = new LinearLayout(requireContext());
            info.setOrientation(LinearLayout.VERTICAL);
            LinearLayout.LayoutParams infoParams =
                    new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            infoParams.leftMargin = dp(10);
            info.setLayoutParams(infoParams);

            TextView name = new TextView(requireContext());
            name.setText(
                    TextUtils.isEmpty(attachment.name) ? "附件" : attachment.name);
            name.setTextColor(requireContext().getColor(R.color.sk_ink));
            name.setTextSize(12);
            name.setTypeface(null, Typeface.BOLD);
            name.setSingleLine(true);
            name.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            info.addView(name);

            TextView meta = new TextView(requireContext());
            meta.setText(formatSize(attachment.sizeBytes) + " · 点击下载");
            meta.setTextColor(requireContext().getColor(R.color.sk_muted));
            meta.setTextSize(9);
            meta.setPadding(0, dp(2), 0, 0);
            info.addView(meta);
            row.addView(info);

            ImageView download = new ImageView(requireContext());
            download.setLayoutParams(new LinearLayout.LayoutParams(dp(18), dp(18)));
            download.setImageResource(R.drawable.ic_download);
            download.setImageTintList(
                    ColorStateList.valueOf(requireContext().getColor(R.color.sk_primary)));
            row.addView(download);
            card.addView(row);
        }

        card.setOnClickListener(v -> downloadAttachment(attachment, /* openAfter= */ true));
        if ("image".equals(attachment.kind)) {
            card.setOnLongClickListener(
                    v -> {
                        showFavoriteDialog(attachment);
                        return true;
                    });
        }
        return card;
    }

    private View buildDateDivider(String label) {
        LinearLayout divider = new LinearLayout(requireContext());
        divider.setOrientation(LinearLayout.HORIZONTAL);
        divider.setGravity(Gravity.CENTER_VERTICAL);
        divider.setPadding(0, dp(12), 0, dp(8));

        View left = new View(requireContext());
        left.setBackgroundColor(requireContext().getColor(R.color.sk_line));
        divider.addView(
                left, new LinearLayout.LayoutParams(0, dp(1), 1f));

        TextView text = new TextView(requireContext());
        text.setText(label);
        text.setTextColor(requireContext().getColor(R.color.sk_muted));
        text.setTextSize(9);
        text.setPadding(dp(10), 0, dp(10), 0);
        divider.addView(text);

        View right = new View(requireContext());
        right.setBackgroundColor(requireContext().getColor(R.color.sk_line));
        divider.addView(
                right, new LinearLayout.LayoutParams(0, dp(1), 1f));
        return divider;
    }

    private void bindImage(ImageView image, Attachment attachment) {
        boolean animated = isAnimatedImage(attachment);
        String localUri = localUriFor(attachment.fileId);
        if (localUri != null) {
            if (animated) {
                loadAnimatedFromUri(image, Uri.parse(localUri));
            } else {
                loadImageFromUri(image, attachment, Uri.parse(localUri));
            }
            return;
        }
        if (animated) {
            bindAnimatedImage(image, attachment);
        } else {
            bindThumbnail(image, attachment);
        }
    }

    private static boolean isAnimatedImage(Attachment attachment) {
        if (!"image".equals(attachment.kind)) {
            return false;
        }
        String mime = attachment.mime == null ? "" : attachment.mime.toLowerCase(Locale.ROOT);
        String name = attachment.name == null ? "" : attachment.name.toLowerCase(Locale.ROOT);
        return mime.equals("image/gif") || name.endsWith(".gif");
    }

    private void bindAnimatedImage(ImageView image, Attachment attachment) {
        String key = attachment.fileId + ":original";
        mThumbViews.computeIfAbsent(key, unused -> new ArrayList<>()).add(image);
        String path = mThumbPaths.get(key);
        if (path != null) {
            loadAnimatedImage(image, path);
        } else {
            requestAnimatedImage(attachment.fileId, key);
        }
    }

    private void requestAnimatedImage(String fileId, String key) {
        if (TextUtils.isEmpty(fileId) || mThumbRequested.contains(key)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            return;
        }
        mThumbRequested.add(key);
        long downloadId = runtime.startCachedDownload(fileId, "original");
        mDownloads.put(
                downloadId,
                new DownloadTask(
                        fileId, null, DownloadPurpose.THUMBNAIL, key, /* animated= */ true));
    }

    private void loadAnimatedFromUri(ImageView image, Uri uri) {
        ContentResolver resolver = requireContext().getContentResolver();
        mImageExecutor.execute(
                () -> {
                    Drawable drawable = decodeAnimated(resolver, uri);
                    if (drawable == null) {
                        Bitmap bitmap = decodeSampled(resolver, uri, 480);
                        if (bitmap != null) {
                            mMainHandler.post(
                                    () -> {
                                        if (image.getParent() != null) {
                                            image.setImageBitmap(bitmap);
                                        }
                                    });
                        }
                        return;
                    }
                    mMainHandler.post(
                            () -> {
                                if (image.getParent() != null) {
                                    image.setImageDrawable(startAnimated(drawable));
                                }
                            });
                });
    }

    private void loadAnimatedImage(ImageView image, String path) {
        mImageExecutor.execute(
                () -> {
                    Drawable drawable = decodeAnimated(path);
                    if (drawable == null) {
                        Bitmap bitmap = decodeSampled(path, 480);
                        if (bitmap != null) {
                            mMainHandler.post(
                                    () -> {
                                        if (image.getParent() != null) {
                                            image.setImageBitmap(bitmap);
                                        }
                                    });
                        }
                        return;
                    }
                    mMainHandler.post(
                            () -> {
                                if (image.getParent() != null) {
                                    image.setImageDrawable(startAnimated(drawable));
                                }
                            });
                });
    }

    @Nullable
    private static Drawable decodeAnimated(String path) {
        try {
            ImageDecoder.Source source = ImageDecoder.createSource(new File(path));
            return ImageDecoder.decodeDrawable(source);
        } catch (Exception e) {
            return null;
        }
    }

    @Nullable
    private static Drawable decodeAnimated(ContentResolver resolver, Uri uri) {
        try {
            ImageDecoder.Source source = ImageDecoder.createSource(resolver, uri);
            return ImageDecoder.decodeDrawable(source);
        } catch (Exception e) {
            return null;
        }
    }

    private static Drawable startAnimated(Drawable drawable) {
        if (drawable instanceof AnimatedImageDrawable) {
            AnimatedImageDrawable animated = (AnimatedImageDrawable) drawable;
            animated.setRepeatCount(AnimatedImageDrawable.REPEAT_INFINITE);
            animated.start();
        }
        return drawable;
    }

    private void loadImageFromUri(ImageView image, Attachment attachment, Uri uri) {
        mThumbViews
                .computeIfAbsent(attachment.fileId, unused -> new ArrayList<>())
                .add(image);
        String key = attachment.fileId + ":local";
        Bitmap cached = ThumbnailCache.get(key);
        if (cached != null) {
            image.setImageBitmap(cached);
            return;
        }
        if (!mThumbLoading.add(key)) {
            return;
        }
        ContentResolver resolver = requireContext().getContentResolver();
        mImageExecutor.execute(
                () -> {
                    Bitmap bitmap = decodeSampled(resolver, uri, 480);
                    mMainHandler.post(
                            () -> {
                                mThumbLoading.remove(key);
                                if (bitmap != null) {
                                    ThumbnailCache.put(key, bitmap);
                                    applyThumbnailToViews(attachment.fileId, bitmap);
                                } else {
                                    // Persisted URI may no longer be readable.
                                    bindThumbnail(image, attachment);
                                }
                            });
                });
    }

    private void bindThumbnail(ImageView image, Attachment attachment) {
        mThumbViews.computeIfAbsent(attachment.fileId, key -> new ArrayList<>()).add(image);
        String path = mThumbPaths.get(attachment.fileId);
        if (path != null) {
            loadThumbnail(image, attachment.fileId, path);
        } else {
            requestThumbnail(attachment.fileId);
        }
    }

    private void loadThumbnail(ImageView image, String key, String path) {
        Bitmap cached = ThumbnailCache.get(key);
        if (cached != null) {
            image.setImageBitmap(cached);
            return;
        }
        if (!mThumbLoading.add(key)) {
            return;
        }
        mImageExecutor.execute(
                () -> {
                    Bitmap bitmap = decodeSampled(path, 480);
                    mMainHandler.post(
                            () -> {
                                mThumbLoading.remove(key);
                                if (bitmap == null) {
                                    return;
                                }
                                ThumbnailCache.put(key, bitmap);
                                applyThumbnailToViews(key, bitmap);
                            });
                });
    }

    private void applyThumbnailToViews(String key, Bitmap bitmap) {
        List<ImageView> views = mThumbViews.get(key);
        if (views == null) {
            return;
        }
        for (ImageView view : views) {
            if (view.getParent() != null) {
                view.setImageBitmap(bitmap);
            }
        }
    }

    private void requestThumbnail(String fileId) {
        if (TextUtils.isEmpty(fileId) || mThumbRequested.contains(fileId)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            return;
        }
        mThumbRequested.add(fileId);
        long downloadId = runtime.startCachedDownload(fileId, "thumb");
        mDownloads.put(
                downloadId,
                new DownloadTask(fileId, null, DownloadPurpose.THUMBNAIL));
    }

    private void loadOlderMessages() {
        if (mLoadingOlder || !mHasOlder || TextUtils.isEmpty(mChannelId)) {
            return;
        }
        dismissInputSurfaces();
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            return;
        }
        mLoadingOlder = true;
        renderMessages(false);
        runtime.loadOlderMessages(mChannelId);
    }

    private void sendMessage() {
        String body = buildMessageBody();
        if (body.isEmpty()) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            toast("正在启动，请稍候");
            return;
        }
        runtime.sendChatMessage(body);
        mInput.setText("");
        updateSendState();
        scrollToBottom();
    }

    private void updateSendState() {
        if (mSend == null || mInput == null) {
            return;
        }
        boolean enabled = mInput.getText().toString().trim().length() > 0;
        mSend.setAlpha(enabled ? 1f : 0.4f);
        mSend.setEnabled(enabled);
    }

    private void showAttachMenu() {
        if (mPendingUpload != null) {
            toast("请等待当前附件上传完成");
            return;
        }
        PopupMenu menu = new PopupMenu(requireContext(), mAttach);
        menu.getMenu().add(0, 0, 0, "图片");
        menu.getMenu().add(0, 1, 1, "文件");
        menu.setOnMenuItemClickListener(
                item -> {
                    if (item.getItemId() == 0) {
                        mFilePicker.launch(new String[] {"image/*"});
                    } else {
                        mFilePicker.launch(new String[] {"*/*"});
                    }
                    return true;
                });
        menu.show();
    }

    private void showMoreMenu() {
        new android.app.AlertDialog.Builder(requireContext())
                .setTitle(TextUtils.isEmpty(mChannelName) ? "文字频道" : mChannelName)
                .setItems(
                        new String[] {"刷新消息"},
                        (dialog, which) -> openChannel())
                .setNegativeButton("关闭", null)
                .show();
    }

    private void sendSticker(EmojiPanelView.Sticker sticker) {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            toast("正在启动，请稍候");
            return;
        }
        runtime.sendChatAttachment(
                sticker.fileId,
                "image",
                sticker.name,
                sticker.mime,
                sticker.sizeBytes,
                /* sticker= */ true);
        scrollToBottom();
    }

    private void showFavoriteDialog(Attachment attachment) {
        if (attachment == null || !"image".equals(attachment.kind)) {
            return;
        }
        Context context = requireContext();
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            toast("正在启动，请稍候");
            return;
        }
        boolean saved = mStickerFileIds.contains(attachment.fileId);
        String action = saved ? "取消收藏" : "收藏为表情";
        new AlertDialog.Builder(context)
                .setTitle("表情")
                .setItems(
                        new String[] {action},
                        (dialog, which) -> {
                            if (saved) {
                                runtime.removeSticker(attachment.fileId);
                                toast("已取消收藏");
                                return;
                            }
                            runtime.addSticker(attachment.fileId);
                            toast("已收藏为表情");
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void uploadAttachment(Uri uri) {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            toast("正在启动，请稍候");
            return;
        }
        String name = "";
        long size = 0;
        ContentResolver resolver = requireContext().getContentResolver();
        try (Cursor cursor =
                resolver.query(
                        uri,
                        new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE},
                        null,
                        null,
                        null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int nameIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                int sizeIndex = cursor.getColumnIndex(OpenableColumns.SIZE);
                if (nameIndex >= 0) {
                    name = cursor.getString(nameIndex);
                }
                if (sizeIndex >= 0 && !cursor.isNull(sizeIndex)) {
                    size = cursor.getLong(sizeIndex);
                }
            }
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.ui] query picked attachment failed");
        }
        if (TextUtils.isEmpty(name)) {
            name = "attachment";
        }
        String mime = resolver.getType(uri);
        if (TextUtils.isEmpty(mime)) {
            mime = "application/octet-stream";
        }
        if (size <= 0) {
            try (android.content.res.AssetFileDescriptor descriptor =
                    resolver.openAssetFileDescriptor(uri, "r")) {
                if (descriptor != null) {
                    size = descriptor.getLength();
                }
            } catch (Exception e) {
                VeloLog.w(TAG, "[velo.ui] resolve attachment size failed");
            }
        }

        try {
            resolver.takePersistableUriPermission(
                    uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // Some document providers do not offer a persistable grant.
            VeloLog.w(TAG, "[velo.ui] attachment uri is not persistable");
        }

        PendingUpload pending = new PendingUpload();
        pending.name = name;
        pending.mime = mime;
        pending.kind = kindFromMime(mime);
        pending.sizeBytes = size;
        pending.uri = uri.toString();
        mPendingUpload = pending;
        mAttach.setAlpha(0.4f);
        showUploadStatus("正在准备上传 " + name + "…");

        String finalName = name;
        runtime.startUploadUri(
                uri,
                (uploadId, error) -> {
                    if (error != null || uploadId <= 0) {
                        mPendingUpload = null;
                        mAttach.setAlpha(1f);
                        hideUploadStatus();
                        toast("附件上传失败");
                        return;
                    }
                    pending.id = uploadId;
                    showUploadStatus("正在上传 " + finalName + "…");
                });
    }

    private void handleUploadProgress(@Nullable String payload) {
        PendingUpload pending = mPendingUpload;
        if (pending == null || pending.id <= 0 || payload == null) {
            return;
        }
        try {
            JSONObject progress = new JSONObject(payload);
            if ((long) progress.optDouble("upload_id", 0) != pending.id) {
                return;
            }
            int percent =
                    (int) Math.round(progress.optDouble("overall_progress", 0) * 100);
            showUploadStatus("正在上传 " + pending.name + "… " + percent + "%");
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad upload.progress payload");
        }
    }

    private void handleUploadCompleted(@Nullable String payload) {
        PendingUpload pending = mPendingUpload;
        if (pending == null || payload == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            if ((long) root.optDouble("upload_id", 0) != pending.id) {
                return;
            }
            JSONObject file = root.optJSONObject("file");
            if (file == null) {
                resetUpload();
                return;
            }
            String fileId = file.optString("id", "");
            String mime = file.optString("mime", pending.mime);
            String kind = file.optString("kind", pending.kind);
            long size = (long) file.optDouble("size_bytes", (double) pending.sizeBytes);
            VeloRuntime runtime = runtime();
            if (runtime == null || fileId.isEmpty()) {
                resetUpload();
                return;
            }
            rememberLocalAttachment(fileId, pending.uri);
            runtime.sendChatAttachment(fileId, kind, pending.name, mime, size);
            toast("附件已发送");
            resetUpload();
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad upload.completed payload");
            resetUpload();
        }
    }

    private void handleUploadFailed(@Nullable String payload) {
        PendingUpload pending = mPendingUpload;
        if (pending == null || !isPendingUploadEvent(payload)) {
            return;
        }
        resetUpload();
        toast("附件上传失败，请重试");
    }

    private boolean isPendingUploadEvent(@Nullable String payload) {
        PendingUpload pending = mPendingUpload;
        if (pending == null || payload == null) {
            return false;
        }
        try {
            return (long) new JSONObject(payload).optDouble("upload_id", 0) == pending.id;
        } catch (JSONException e) {
            return false;
        }
    }

    private void resetUpload() {
        mPendingUpload = null;
        if (mAttach != null) {
            mAttach.setAlpha(1f);
        }
        hideUploadStatus();
    }

    private void downloadAttachment(Attachment attachment, boolean openAfter) {
        if (openAfter && openLocalAttachment(attachment)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null || attachment.fileId.isEmpty()) {
            return;
        }
        long downloadId = runtime.startCachedDownload(attachment.fileId, "original");
        mDownloads.put(
                downloadId,
                new DownloadTask(
                        attachment.fileId,
                        attachment,
                        openAfter
                                ? DownloadPurpose.OPEN
                                : DownloadPurpose.THUMBNAIL));
        if (openAfter) {
            showUploadStatus("正在下载 " + attachment.name + "…");
        }
    }

    private void handleDownloadProgress(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject progress = new JSONObject(payload);
            long downloadId = (long) progress.optDouble("download_id", 0);
            DownloadTask task = mDownloads.get(downloadId);
            if (task == null || task.purpose != DownloadPurpose.OPEN) {
                return;
            }
            long total = (long) progress.optDouble("total_bytes", 0);
            long done = (long) progress.optDouble("downloaded_bytes", 0);
            if (total > 0) {
                showUploadStatus(
                        "正在下载 "
                                + task.attachment.name
                                + "… "
                                + (done * 100 / total)
                                + "%");
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad download.progress payload");
        }
    }

    private void handleDownloadCompleted(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            long downloadId = (long) root.optDouble("download_id", 0);
            DownloadTask task = mDownloads.remove(downloadId);
            if (task == null) {
                return;
            }
            JSONObject file = root.optJSONObject("file");
            String path = file == null ? "" : file.optString("local_path", "");
            if (path.isEmpty()) {
                return;
            }
            if (task.purpose == DownloadPurpose.AVATAR) {
                mAvatarPaths.put(task.fileId, path);
                loadAvatarBitmap(task.fileId, path);
            } else if (task.purpose == DownloadPurpose.THUMBNAIL) {
                String key = TextUtils.isEmpty(task.imageKey) ? task.fileId : task.imageKey;
                mThumbPaths.put(key, path);
                List<ImageView> views = mThumbViews.get(key);
                if (views != null) {
                    for (ImageView view : views) {
                        if (task.animated) {
                            loadAnimatedImage(view, path);
                        } else {
                            loadThumbnail(view, key, path);
                        }
                    }
                }
            } else {
                hideUploadStatus();
                openFile(path, task.attachment.mime, task.attachment.name);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad download.completed payload");
        }
    }

    private void handleDownloadFailed(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        VeloLog.w(TAG, "[velo.ui] download failed: " + payload);
        try {
            long downloadId = (long) new JSONObject(payload).optDouble("download_id", 0);
            DownloadTask task = mDownloads.remove(downloadId);
            if (task != null && task.purpose == DownloadPurpose.AVATAR) {
                mAvatarRequested.remove(task.fileId);
            } else if (task != null && task.purpose == DownloadPurpose.OPEN) {
                hideUploadStatus();
                toast("附件下载失败");
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad download.failed payload");
        }
    }

    private boolean openLocalAttachment(Attachment attachment) {
        String localUri = localUriFor(attachment.fileId);
        if (localUri == null) {
            return false;
        }
        try {
            Intent intent =
                    new Intent(Intent.ACTION_VIEW)
                            .setDataAndType(
                                    Uri.parse(localUri),
                                    TextUtils.isEmpty(attachment.mime)
                                            ? "application/octet-stream"
                                            : attachment.mime)
                            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            startActivity(intent);
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    private SharedPreferences localAttachmentPrefs() {
        return requireContext()
                .getSharedPreferences(LOCAL_ATTACHMENT_PREFS, Context.MODE_PRIVATE);
    }

    private void rememberLocalAttachment(String fileId, String uri) {
        if (TextUtils.isEmpty(fileId) || TextUtils.isEmpty(uri)) {
            return;
        }
        localAttachmentPrefs().edit().putString(fileId, uri).apply();
    }

    @Nullable
    private String localUriFor(String fileId) {
        if (TextUtils.isEmpty(fileId)) {
            return null;
        }
        return localAttachmentPrefs().getString(fileId, null);
    }

    private void openFile(String path, String mime, String name) {
        File file = new File(path);
        if (!file.exists()) {
            toast("文件不存在");
            return;
        }
        try {
            Uri uri =
                    FileProvider.getUriForFile(
                            requireContext(),
                            requireContext().getPackageName() + ".fileprovider",
                            file);
            Intent intent =
                    new Intent(Intent.ACTION_VIEW)
                            .setDataAndType(
                                    uri,
                                    TextUtils.isEmpty(mime)
                                            ? "application/octet-stream"
                                            : mime)
                            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            startActivity(intent);
        } catch (Exception e) {
            toast(TextUtils.isEmpty(name) ? "没有可以打开该文件的应用" : "无法打开 " + name);
        }
    }

    private static Bitmap decodeSampled(ContentResolver resolver, Uri uri, int maxSize) {
        try {
            BitmapFactory.Options bounds = new BitmapFactory.Options();
            bounds.inJustDecodeBounds = true;
            try (InputStream input = resolver.openInputStream(uri)) {
                if (input == null) {
                    return null;
                }
                BitmapFactory.decodeStream(input, null, bounds);
            }
            if (bounds.outWidth <= 0 || bounds.outHeight <= 0) {
                return null;
            }
            int sample = 1;
            while (bounds.outWidth / (sample * 2) >= maxSize
                    || bounds.outHeight / (sample * 2) >= maxSize) {
                sample *= 2;
            }
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inSampleSize = sample;
            try (InputStream input = resolver.openInputStream(uri)) {
                if (input == null) {
                    return null;
                }
                return BitmapFactory.decodeStream(input, null, options);
            }
        } catch (Exception e) {
            VeloLog.w(TAG, "[velo.ui] decode local attachment failed");
            return null;
        }
    }

    private static Bitmap decodeSampled(String path, int maxSize) {
        BitmapFactory.Options bounds = new BitmapFactory.Options();
        bounds.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(path, bounds);
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) {
            return null;
        }
        int sample = 1;
        while (bounds.outWidth / (sample * 2) >= maxSize
                || bounds.outHeight / (sample * 2) >= maxSize) {
            sample *= 2;
        }
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inSampleSize = sample;
        return BitmapFactory.decodeFile(path, options);
    }

    private void scrollToBottom() {
        if (mScroll == null) {
            return;
        }
        mScroll.post(
                () -> {
                    View child = mScroll.getChildAt(0);
                    if (child != null) {
                        mScroll.scrollTo(0, child.getHeight());
                    }
                });
    }

    private void showUploadStatus(String text) {
        if (mUploadStatus != null) {
            mUploadStatus.setText(text);
            mUploadStatus.setVisibility(View.VISIBLE);
        }
    }

    private void hideUploadStatus() {
        if (mUploadStatus != null) {
            mUploadStatus.setVisibility(View.GONE);
        }
    }

    private boolean isMine(Message message) {
        return !message.senderId.isEmpty() && message.senderId.equals(myUserId());
    }

    private String myUserId() {
        String payload = app().getLastAuthUserJson();
        if (payload == null || payload.isEmpty()) {
            return "";
        }
        try {
            return new JSONObject(payload).optString("id", "");
        } catch (JSONException e) {
            return "";
        }
    }

    private boolean matchesChannel(@Nullable String payload) {
        if (payload == null) {
            return false;
        }
        try {
            return mChannelId.equals(new JSONObject(payload).optString("channel_id", ""));
        } catch (JSONException e) {
            return false;
        }
    }

    /**
     * 频道级错误只显示当前频道的；没有 channel_id 的错误视为全局错误。
     * 避免旧页面延迟到达的 chat.error 串到新频道页面。
     */
    private boolean matchesChannelOrGlobal(@Nullable String payload) {
        if (payload == null) {
            return true;
        }
        try {
            JSONObject root = new JSONObject(payload);
            String channelId = root.optString("channel_id", "");
            return channelId.isEmpty() || mChannelId.equals(channelId);
        } catch (JSONException e) {
            return true;
        }
    }

    private void handleSignalingState(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            if (new JSONObject(payload).optInt("code", 0) == 4001) {
                SessionExitState.markKicked();
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad signaling.state payload");
        }
    }

    private void scheduleRedirectToLogin() {
        if (mRedirecting || getView() == null) {
            return;
        }
        mRedirecting = true;
        getView().post(this::redirectToLogin);
    }

    private void redirectToLogin() {
        if (!isAdded() || getActivity() == null || getActivity().isFinishing()) {
            return;
        }
        String notice = SessionExitState.consumeNotice();
        NewPageActivity.startLogin(requireActivity(), notice);
    }

    private static String errorCode(@Nullable String payload) {
        if (payload == null) {
            return "";
        }
        try {
            return new JSONObject(payload).optString("code", "");
        } catch (JSONException e) {
            return "";
        }
    }

    private String chatErrorMessage(@Nullable String payload) {
        String code = "";
        String message = "";
        if (payload != null) {
            try {
                JSONObject error = new JSONObject(payload);
                code = error.optString("code", "");
                message = error.optString("message", "");
            } catch (JSONException e) {
                VeloLog.w(TAG, "[velo.ui] bad chat.error payload");
            }
        }
        switch (code) {
            case "not_in_channel":
                return "请先加入频道";
            case "message_too_large":
                return "消息过长";
            case "invalid_message":
                return "消息内容不合法";
            case "network_error":
                return "网络请求失败，请检查网络";
            case "attachment_not_found":
                return "附件不存在或已过期";
            case "too_many_attachments":
                return "附件数量过多";
            case "delete_offline":
                return "离线时暂不能删除消息";
            case "message_not_deletable":
                return "只能删除自己发送的消息";
            case "delete_failed":
                return "删除失败，请重试";
            default:
                return message.isEmpty() ? "操作失败，请重试" : message;
        }
    }

    private String attachmentLabel(Attachment attachment) {
        String name = TextUtils.isEmpty(attachment.name) ? "图片" : attachment.name;
        return name + " · " + formatSize(attachment.sizeBytes);
    }

    private static String formatSize(long bytes) {
        if (bytes <= 0) {
            return "未知大小";
        }
        if (bytes < 1024) {
            return bytes + " B";
        }
        if (bytes < 1024 * 1024) {
            return String.format(Locale.US, "%.1f KB", bytes / 1024f);
        }
        return String.format(Locale.US, "%.1f MB", bytes / (1024f * 1024f));
    }

    private static String formatTime(long createdAtMs) {
        if (createdAtMs <= 0) {
            return "";
        }
        return new SimpleDateFormat("HH:mm", Locale.getDefault())
                .format(new Date(createdAtMs));
    }

    private static String dayKey(long createdAtMs) {
        Calendar calendar = Calendar.getInstance();
        calendar.setTimeInMillis(createdAtMs);
        return calendar.get(Calendar.YEAR)
                + "-"
                + calendar.get(Calendar.MONTH)
                + "-"
                + calendar.get(Calendar.DAY_OF_MONTH);
    }

    private static String dateLabel(long createdAtMs) {
        Calendar today = Calendar.getInstance();
        Calendar target = Calendar.getInstance();
        target.setTimeInMillis(createdAtMs);
        if (today.get(Calendar.YEAR) == target.get(Calendar.YEAR)
                && today.get(Calendar.DAY_OF_YEAR) == target.get(Calendar.DAY_OF_YEAR)) {
            return "今天";
        }
        today.add(Calendar.DAY_OF_YEAR, -1);
        if (today.get(Calendar.YEAR) == target.get(Calendar.YEAR)
                && today.get(Calendar.DAY_OF_YEAR) == target.get(Calendar.DAY_OF_YEAR)) {
            return "昨天";
        }
        return new SimpleDateFormat("M月d日", Locale.getDefault())
                .format(new Date(createdAtMs));
    }

    private static String initialOf(String name, String fallback) {
        String source = TextUtils.isEmpty(name) ? fallback : name;
        if (TextUtils.isEmpty(source)) {
            return "?";
        }
        return source.trim().substring(0, 1).toUpperCase(Locale.ROOT);
    }

    private static int avatarColor(String seed) {
        int[] palette = {
            0xFF8B5CF6, 0xFF34C9B4, 0xFFFFB86B, 0xFF5B8DEF, 0xFFF2678C, 0xFF6F6BFF
        };
        int hash = seed == null ? 0 : seed.hashCode();
        return palette[Math.abs(hash) % palette.length];
    }

    private static String kindFromMime(String mime) {
        if (mime == null) {
            return "file";
        }
        if (mime.startsWith("image/")) {
            return "image";
        }
        if (mime.startsWith("video/")) {
            return "video";
        }
        return "file";
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }

    private static final class Message {
        String id = "";
        String channelId = "";
        String senderId = "";
        String senderName = "";
        String senderAvatarFileId = "";
        String body = "";
        String displayBody = "";
        String status = "sent";
        long createdAtMs;
        long serverSeq;
        final List<Attachment> attachments = new ArrayList<>();
    }

    private static final class Attachment {
        String fileId = "";
        String kind = "file";
        String name = "";
        String mime = "";
        long sizeBytes;
        boolean sticker;
    }

    private static final class PendingUpload {
        long id;
        String name = "";
        String mime = "";
        String kind = "file";
        long sizeBytes;
        String uri = "";
    }

    private enum DownloadPurpose {
        THUMBNAIL,
        AVATAR,
        OPEN
    }

    private static final class DownloadTask {
        final String fileId;
        final Attachment attachment;
        final DownloadPurpose purpose;
        final String imageKey;
        final boolean animated;

        DownloadTask(String fileId, Attachment attachment, DownloadPurpose purpose) {
            this(fileId, attachment, purpose, fileId, false);
        }

        DownloadTask(
                String fileId,
                Attachment attachment,
                DownloadPurpose purpose,
                String imageKey,
                boolean animated) {
            this.fileId = fileId;
            this.attachment = attachment;
            this.purpose = purpose;
            this.imageKey = imageKey;
            this.animated = animated;
        }
    }
}
