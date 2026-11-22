// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.Typeface;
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
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import org.chromium.components.embedder_support.view.ContentView;
import org.chromium.components.embedder_support.view.ContentViewRenderView;
import org.chromium.content_public.browser.Visibility;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.IntentRequestTracker;
import org.chromium.ui.base.ViewAndroidDelegate;

/**
 * Velo 主界面。
 *
 * <p>启动时先显示登录/注册页；登录态来自进程级 VeloRuntime，Activity 重建不会丢失。
 * 登录成功后显示底部 Tab（语音 / 导航 / 我的），「我的」里可退出登录。
 */
@JNINamespace("velo")
public class VeloActivity extends Activity implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";

    private static final String EXTRA_START_URL = "org.chromium.velo.START_URL";
    private static final String DEFAULT_START_URL = "about:blank";

    // 调试用：adb start 传入，触发认证流程，不需要正式登录 UI。
    private static final String EXTRA_AUTH_MODE = "velo_auth_mode";
    private static final String EXTRA_AUTH_USERNAME = "velo_auth_username";
    private static final String EXTRA_AUTH_PASSWORD = "velo_auth_password";
    private static final String EXTRA_AUTH_URL = "velo_auth_url";
    private static final String EXTRA_AUTH_TAB = "velo_auth_tab";
    private static final String EXTRA_AUTH_SESSION_ID = "velo_auth_session_id";
    private static final String EXTRA_AUTH_OLD_PASSWORD = "velo_auth_old_password";
    private static final String EXTRA_AUTH_NEW_PASSWORD = "velo_auth_new_password";
    private static final String EXTRA_CHAT_BODY = "velo_chat_body";

    private static final int TAB_VOICE = 0;
    private static final int TAB_NAVIGATION = 1;
    private static final int TAB_PROFILE = 2;

    private VeloRuntime mRuntime;
    private Runnable mRuntimeReadyCallback;
    private String mStartUrl;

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
    private boolean mRegisterMode;

    private FrameLayout mTabContent;
    private View mVoiceView;
    private View mNavigationView;
    private View mProfileView;
    private TextView[] mTabButtons;
    private TextView mProfileNameView;
    private TextView mProfileSubtitleView;
    private LinearLayout mSessionsContainer;

    // 「导航」Tab 内部：URL 栏 + WebContents 显示区。
    private EditText mUrlInput;
    private FrameLayout mContentContainer;
    private boolean mWebContentsReady;
    private boolean mAuthDebugCommandRan;

    private ActivityWindowAndroid mWindowAndroid;
    private ContentViewRenderView mContentViewRenderView;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        VeloLog.i(TAG, "[velo.chromium] VeloActivity.onCreate");

        mStartUrl = getIntent().getStringExtra(EXTRA_START_URL);
        if (mStartUrl == null) {
            mStartUrl = DEFAULT_START_URL;
        }

        buildRootUi();
        configureSystemBars();
        applyWindowInsets(mRootContainer);

        // Runtime 由 Application 持有；这里只注册回调，Activity 重建不影响登录态。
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

        // Activity 可能在恢复流程之后才创建；用 Application 缓存的事件恢复 UI。
        String statePayload = app.getLastAuthStatePayload();
        if (statePayload == null || statePayload.isEmpty()) {
            statePayload = "{\"state\":\"" + mRuntime.getAuthState() + "\"}";
        }
        applyAuthStatePayload(statePayload);
        applyAuthUserPayload(app.getLastAuthUserJson());

        maybeRunAuthDebugCommand(app, /*force=*/false);
        if (!mWebContentsReady) {
            VeloActivityJni.get().createWebContents(VeloActivity.this);
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        mAuthDebugCommandRan = false;
        maybeRunAuthDebugCommand((VeloApplication) getApplication(), /*force=*/true);
    }

    /** 调试用：通过 Intent extras 触发登录/注册/登出/恢复。 */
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
            case "logout_all":
                VeloLog.i(TAG, "[velo.auth] debug logout_all");
                mRuntime.logoutAll();
                break;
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
            default:
                VeloLog.w(TAG, "[velo.auth] unknown debug mode: " + mode);
                break;
        }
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

        // 启动早期先展示启动态；Runtime 就绪后再按真实登录态切换。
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
        mAuthSwitchButton.setText("没有账号？注册");
        mAuthSwitchButton.setOnClickListener(v -> toggleAuthMode());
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

        scroll.addView(form, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return scroll;
    }

    private LinearLayout buildMainView() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);

        mTabContent = new FrameLayout(this);
        mVoiceView = buildPlaceholderView("语音", "语音（占位）");
        mNavigationView = buildNavigationView();
        mProfileView = buildProfileView();

        mTabContent.addView(mVoiceView, matchParent());
        mTabContent.addView(mNavigationView, matchParent());
        mTabContent.addView(mProfileView, matchParent());

        LinearLayout tabBar = buildTabBar();

        root.addView(
                mTabContent,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, 0, /* weight= */ 1f));
        root.addView(
                tabBar,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));

        selectTab(TAB_NAVIGATION);
        return root;
    }

    private View buildProfileView() {
        ScrollView scroll = new ScrollView(this);
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setGravity(Gravity.CENTER_HORIZONTAL);
        view.setPadding(dp(24), dp(24), dp(24), dp(24));

        mProfileNameView = new TextView(this);
        mProfileNameView.setText("未登录");
        mProfileNameView.setTextSize(24);
        mProfileNameView.setTypeface(Typeface.DEFAULT_BOLD);
        view.addView(mProfileNameView);

        mProfileSubtitleView = new TextView(this);
        mProfileSubtitleView.setTextSize(14);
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

        scroll.addView(view, new ScrollView.LayoutParams(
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

    private void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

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
        setAuthBusy(true, mRegisterMode ? "注册中…" : "登录中…");
        VeloApplication app = (VeloApplication) getApplication();
        String deviceId = app.getVeloDeviceId();
        String deviceName = DeviceInfo.getDeviceName();
        String platform = DeviceInfo.getPlatform();
        if (mRegisterMode) {
            mRuntime.register(username, password, deviceId, deviceName, platform);
        } else {
            mRuntime.login(username, password, deviceId, deviceName, platform);
        }
    }

    private void toggleAuthMode() {
        mRegisterMode = !mRegisterMode;
        mAuthTitleView.setText(mRegisterMode ? "注册 Velo" : "登录 Velo");
        mAuthPrimaryButton.setText(mRegisterMode ? "注册" : "登录");
        mAuthSwitchButton.setText(
                mRegisterMode ? "已有账号？返回登录" : "没有账号？注册");
        hideAuthError();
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
                showAuthScreen(false);
                applyAuthUserPayload(
                        ((VeloApplication) getApplication()).getLastAuthUserJson());
                if ("profile".equals(getIntent().getStringExtra(EXTRA_AUTH_TAB))) {
                    selectTab(TAB_PROFILE);
                }
                break;
            case "restoring":
                showAuthScreen(true);
                setAuthBusy(true, "正在恢复登录状态…");
                mAuthRetryButton.setVisibility(View.GONE);
                break;
            case "authenticating":
                showAuthScreen(true);
                setAuthBusy(true, mRegisterMode ? "注册中…" : "登录中…");
                hideAuthError();
                mAuthRetryButton.setVisibility(View.GONE);
                break;
            case "logging_out":
                showAuthScreen(true);
                setAuthBusy(true, "正在退出…");
                mAuthRetryButton.setVisibility(View.GONE);
                if (mSessionsContainer != null) {
                    mSessionsContainer.removeAllViews();
                }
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
                showAuthScreen(true);
                setAuthBusy(false, "");
                mAuthRetryButton.setVisibility(View.GONE);
                if (mSessionsContainer != null) {
                    mSessionsContainer.removeAllViews();
                }
                break;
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
            if (displayName.isEmpty()) {
                displayName = username;
            }
            mProfileNameView.setText(displayName);
            mProfileSubtitleView.setText(username.isEmpty() ? "" : "@" + username);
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

    private String mapAuthError(String code, String message) {
        String text;
        switch (code) {
            case "invalid_credentials":
                text = "用户名或密码错误";
                break;
            case "invalid_old_password":
                text = "当前密码错误";
                break;
            case "username_taken":
                text = "用户名已被占用";
                break;
            case "rate_limited":
                text = "尝试过于频繁，请稍后再试";
                break;
            case "network_error":
                text = "网络请求失败，请检查网络";
                break;
            case "storage_error":
                text = "本地凭证保存失败，请重试";
                break;
            case "session_invalid":
                text = "登录已失效，请重新登录";
                break;
            case "session_not_found":
                text = "设备会话不存在";
                break;
            case "invalid_request":
                text = "请求参数不合法";
                break;
            default:
                text = message.isEmpty() ? "操作失败，请重试" : message;
                break;
        }
        return text;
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

    private boolean isDebuggable() {
        return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
    }

    private void showAuthError(String message) {
        mAuthErrorView.setText(message);
        mAuthErrorView.setVisibility(View.VISIBLE);
    }

    private void hideAuthError() {
        mAuthErrorView.setVisibility(View.GONE);
    }

    // ---------------------------------------------------------------------
    // Tab 框架
    // ---------------------------------------------------------------------

    private View buildPlaceholderView(String title, String body) {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setGravity(Gravity.CENTER);

        TextView titleView = new TextView(this);
        titleView.setText(title);
        titleView.setTextSize(22);
        titleView.setTypeface(Typeface.DEFAULT_BOLD);

        TextView bodyView = new TextView(this);
        bodyView.setText(body);
        bodyView.setTextSize(16);
        bodyView.setPadding(0, dp(8), 0, 0);

        view.addView(titleView);
        view.addView(bodyView);
        return view;
    }

    /** 「导航」Tab：上方 URL 栏，下方 WebContents。 */
    private View buildNavigationView() {
        final int pad = dp(8);

        LinearLayout navigation = new LinearLayout(this);
        navigation.setOrientation(LinearLayout.VERTICAL);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setPadding(pad, pad, pad, pad);

        mUrlInput = new EditText(this);
        mUrlInput.setSingleLine(true);
        mUrlInput.setTextSize(16);
        mUrlInput.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        mUrlInput.setImeOptions(EditorInfo.IME_ACTION_GO);
        mUrlInput.setHint("输入网址，如 https://www.baidu.com");
        if (!DEFAULT_START_URL.equals(mStartUrl) && !mStartUrl.isEmpty()) {
            mUrlInput.setText(mStartUrl);
        }

        Button go = new Button(this);
        go.setText("Go");
        go.setOnClickListener(v -> navigateFromInput());
        mUrlInput.setOnEditorActionListener(
                (v, actionId, event) -> {
                    if (actionId == EditorInfo.IME_ACTION_GO
                            || actionId == EditorInfo.IME_ACTION_DONE) {
                        navigateFromInput();
                        return true;
                    }
                    return false;
                });

        bar.addView(
                mUrlInput,
                new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));
        bar.addView(
                go,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));

        mContentContainer = new FrameLayout(this);

        navigation.addView(
                bar,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));
        navigation.addView(
                mContentContainer,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, 0, /* weight= */ 1f));
        return navigation;
    }

    private LinearLayout buildTabBar() {
        LinearLayout tabBar = new LinearLayout(this);
        tabBar.setOrientation(LinearLayout.HORIZONTAL);
        tabBar.setBackgroundColor(0xFFEEEEEE);

        final String[] labels = {"语音", "导航", "我的"};
        mTabButtons = new TextView[labels.length];
        for (int i = 0; i < labels.length; i++) {
            final int index = i;
            TextView tab = new TextView(this);
            tab.setText(labels[i]);
            tab.setTextSize(16);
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
        mVoiceView.setVisibility(tab == TAB_VOICE ? View.VISIBLE : View.GONE);
        mNavigationView.setVisibility(tab == TAB_NAVIGATION ? View.VISIBLE : View.GONE);
        mProfileView.setVisibility(tab == TAB_PROFILE ? View.VISIBLE : View.GONE);

        for (int i = 0; i < mTabButtons.length; i++) {
            boolean selected = i == tab;
            mTabButtons[i].setAlpha(selected ? 1f : 0.5f);
            mTabButtons[i].setTypeface(
                    null, selected ? Typeface.BOLD : Typeface.NORMAL);
        }

        if (tab == TAB_PROFILE && mRuntime != null) {
            mRuntime.loadSessions();
        }
    }

    // ---------------------------------------------------------------------
    // 系统栏 / 导航
    // ---------------------------------------------------------------------

    /** API 30+ 采用 edge-to-edge，并按 system bars / cutout / IME 给根布局加 padding。 */
    private void configureSystemBars() {
        if (Build.VERSION.SDK_INT < 30) {
            return;  // 旧系统默认 decor 会避开系统栏。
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

    private void navigateFromInput() {
        if (!mWebContentsReady) {
            VeloLog.w(TAG, "[velo.chromium] navigate ignored: WebContents not ready");
            return;
        }
        String url = normalizeUrl(mUrlInput.getText().toString());
        if (url.isEmpty()) {
            return;
        }
        mUrlInput.setText(url);
        VeloLog.i(TAG, "[velo.chromium] navigate: " + url);
        VeloActivityJni.get().loadUrl(VeloActivity.this, url);
    }

    private static String normalizeUrl(String input) {
        String url = input == null ? "" : input.trim();
        if (url.isEmpty()) {
            return "";
        }
        if (url.contains("://")
                || url.startsWith("about:")
                || url.startsWith("data:")
                || url.startsWith("file:")
                || url.startsWith("javascript:")) {
            return url;
        }
        return "https://" + url;
    }

    // ---------------------------------------------------------------------
    // WebContents 生命周期
    // ---------------------------------------------------------------------

    /** Native 创建好 WebContents 后回调；在 UI 线程执行。 */
    @CalledByNative
    private void onWebContentsReady(WebContents webContents) {
        VeloLog.i(TAG, "[velo.chromium] onWebContentsReady");

        IntentRequestTracker intentRequestTracker =
                IntentRequestTracker.createFromActivity(this);
        mWindowAndroid = new ActivityWindowAndroid(this, true, intentRequestTracker, null, true);

        ContentView contentView = ContentView.createContentView(this, webContents);
        ViewAndroidDelegate viewDelegate = new VeloViewAndroidDelegate(contentView);
        webContents.setDelegates(
                "",
                viewDelegate,
                contentView,
                mWindowAndroid,
                WebContents.createDefaultInternalsHolder());

        mContentViewRenderView = new ContentViewRenderView(this);
        mContentViewRenderView.onNativeLibraryLoaded(mWindowAndroid);

        mContentContainer.addView(mContentViewRenderView, matchParent());
        mContentContainer.addView(contentView, matchParent());

        // 等第一次布局完成后再 setCurrentWebContents，避免 0x0 viewport。
        mContentViewRenderView.post(
                () -> {
                    mContentViewRenderView.setCurrentWebContents(webContents);
                    webContents.updateWebContentsVisibility(Visibility.VISIBLE);
                    mWebContentsReady = true;
                    if (!mStartUrl.isEmpty()) {
                        mUrlInput.setText(mStartUrl);
                        VeloActivityJni.get().loadUrl(VeloActivity.this, mStartUrl);
                    }
                });
    }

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
                toast("密码已修改");
                break;
            case "auth.password.error":
                toast(errorMessageFromPayload(payload));
                break;
            default:
                break;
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
        // Runtime 归 Application 所有，Activity 销毁时不停止/销毁。
        mRuntime = null;
        super.onDestroy();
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
