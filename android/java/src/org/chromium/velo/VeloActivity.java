// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import org.chromium.base.CommandLine;
import org.chromium.base.library_loader.LibraryLoader;
import org.chromium.base.library_loader.LibraryProcessType;
import org.chromium.components.embedder_support.view.ContentView;
import org.chromium.components.embedder_support.view.ContentViewRenderView;
import org.chromium.content_public.browser.BrowserStartupController;
import org.chromium.content_public.browser.Visibility;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.IntentRequestTracker;
import org.chromium.ui.base.ViewAndroidDelegate;

/**
 * Boots the Chromium Content browser process, then shows a WebContents using the
 * Android "three-piece" set: WebContents + ContentView + ContentViewRenderView.
 */
@JNINamespace("velo")
public class VeloActivity extends Activity implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";

    private VeloRuntime mRuntime;
    private TextView mStatus;
    private boolean mBrowserStarted;

    private ActivityWindowAndroid mWindowAndroid;
    private ContentViewRenderView mContentViewRenderView;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "[velo.chromium] VeloActivity.onCreate");

        if (!CommandLine.isInitialized()) {
            ((VeloApplication) getApplication()).initCommandLine();
        }

        LibraryLoader.getInstance().ensureInitialized();

        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setPadding(48, 48, 48, 48);
        mStatus = new TextView(this);
        mStatus.setText("starting...");
        layout.addView(
                mStatus,
                new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));
        setContentView(layout);

        Log.i(TAG, "[velo.chromium] starting browser process...");
        BrowserStartupController.getInstance()
                .startBrowserProcessesAsync(
                        LibraryProcessType.PROCESS_BROWSER,
                        /* startGpuProcess= */ true,
                        /* startMinimalBrowser= */ false,
                        /* singleProcess= */ false,
                        /* scheduleFlushStartupTasks= */ false,
                        new BrowserStartupController.StartupCallback() {
                            @Override
                            public void onSuccess(
                                    BrowserStartupController.StartupMetrics metrics) {
                                Log.i(TAG, "[velo.chromium] browser process started");
                                mBrowserStarted = true;
                                mRuntime = new VeloRuntime(VeloActivity.this);
                                mRuntime.start();
                                // 阶段 2 验证：从后台线程发一个事件，确认回调被切回 UI 线程。
                                mRuntime.simulateBackgroundEvent(
                                        "debug.background", "posted-off-ui");
                                // 阶段 3.1：应用级 HTTP 请求，结果通过事件回到 onEvent。
                                int requestId =
                                        mRuntime.fetch("https://www.baidu.com/robots.txt");
                                Log.i(TAG, "[velo.chromium] fetch request_id=" + requestId);
                                // 阶段 3.2：连接 WebSocket echo 并发送一条消息。
                                int wsId =
                                        mRuntime.connectWebSocket(
                                                "wss://ws.postman-echo.com/raw");
                                mRuntime.sendWebSocketText(wsId, "hello from velo");
                                Log.i(TAG, "[velo.chromium] ws connection_id=" + wsId);
                                appendStatus("[velo.chromium] browser started; creating WebContents...");
                                VeloActivityJni.get().createWebContents(VeloActivity.this);
                            }

                            @Override
                            public void onFailure() {
                                Log.e(TAG, "[velo.chromium] browser startup FAILED");
                                appendStatus("[velo.chromium] browser startup FAILED");
                            }
                        });
    }

    /** Called from native once a WebContents exists; runs on the UI thread. */
    @CalledByNative
    private void onWebContentsReady(WebContents webContents) {
        Log.i(TAG, "[velo.chromium] onWebContentsReady");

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

        FrameLayout root = new FrameLayout(this);
        root.addView(
                mContentViewRenderView,
                new FrameLayout.LayoutParams(
                        FrameLayout.LayoutParams.MATCH_PARENT,
                        FrameLayout.LayoutParams.MATCH_PARENT));
        root.addView(
                contentView,
                new FrameLayout.LayoutParams(
                        FrameLayout.LayoutParams.MATCH_PARENT,
                        FrameLayout.LayoutParams.MATCH_PARENT));
        setContentView(root);
        contentView.requestFocus();

        // setCurrentWebContents() sizes the WebContents with the render view's
        // current width/height. Right after setContentView() the first layout has
        // not run yet, so those are 0 and the page would get a 0x0 viewport.
        // Defer to the next UI turn so the page is laid out at the real size.
        mContentViewRenderView.post(
                () -> {
                    mContentViewRenderView.setCurrentWebContents(webContents);
                    webContents.updateWebContentsVisibility(Visibility.VISIBLE);
                    // Only start navigating once the view is attached and
                    // visible; starting earlier drops the first paint.
                    VeloActivityJni.get().loadStartUrl(VeloActivity.this);
                });
    }

    @Override
    public void onEvent(final String type, final String payload) {
        Log.i(TAG, "[velo.chromium] event: " + type + " " + payload);
    }

    @Override
    protected void onDestroy() {
        if (mRuntime != null) {
            mRuntime.stop();
            mRuntime.destroy();
            mRuntime = null;
        }
        super.onDestroy();
    }

    private void appendStatus(String line) {
        Log.i(TAG, line);
        if (mStatus != null) {
            mStatus.setText(line + "\n" + mStatus.getText());
        }
    }

    @NativeMethods
    interface Natives {
        void createWebContents(VeloActivity activity);

        void loadStartUrl(VeloActivity activity);
    }
}
