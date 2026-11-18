// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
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
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.components.embedder_support.view.ContentView;
import org.chromium.components.embedder_support.view.ContentViewRenderView;
import org.chromium.content_public.browser.Visibility;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.IntentRequestTracker;
import org.chromium.ui.base.ViewAndroidDelegate;

/**
 * Velo 主界面：底部 3 个 Tab（语音 / 导航 / 我的）。
 * 「导航」Tab 复用当前加载 H5 的能力（URL 栏 + WebContents），其余为占位。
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

    private static final int TAB_VOICE = 0;
    private static final int TAB_NAVIGATION = 1;
    private static final int TAB_PROFILE = 2;

    private VeloRuntime mRuntime;
    private Runnable mRuntimeReadyCallback;
    private String mStartUrl;

    private View mRoot;
    private FrameLayout mTabContent;
    private View mVoiceView;
    private View mNavigationView;
    private View mProfileView;
    private TextView[] mTabButtons;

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

        setupTabsUi();
        configureSystemBars();
        applyWindowInsets(mRoot);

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
        maybeRunAuthDebugCommand(app);
        if (!mWebContentsReady) {
            VeloActivityJni.get().createWebContents(VeloActivity.this);
        }
    }

    /** 调试用：通过 Intent extras 触发登录/注册/登出/恢复。 */
    private void maybeRunAuthDebugCommand(VeloApplication app) {
        if (mAuthDebugCommandRan || mRuntime == null) {
            return;
        }
        String mode = getIntent().getStringExtra(EXTRA_AUTH_MODE);
        if (mode == null) {
            return;
        }
        mAuthDebugCommandRan = true;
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
            default:
                VeloLog.w(TAG, "[velo.auth] unknown debug mode: " + mode);
                break;
        }
    }

    // ---------------------------------------------------------------------
    // Tab 框架
    // ---------------------------------------------------------------------

    private void setupTabsUi() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);

        mTabContent = new FrameLayout(this);
        mVoiceView = buildPlaceholderView("语音", "语音（占位）");
        mNavigationView = buildNavigationView();
        mProfileView = buildPlaceholderView("我的", "我的（占位）");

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

        setContentView(root);
        mRoot = root;
        selectTab(TAB_NAVIGATION);
    }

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

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }

    @NativeMethods
    interface Natives {
        void createWebContents(VeloActivity activity);

        void loadUrl(VeloActivity activity, String url);
    }
}
