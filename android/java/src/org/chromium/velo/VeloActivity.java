// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
import android.os.Bundle;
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

    // 启动页由宿主指定；默认空白页，后续由业务层替换。
    private static final String EXTRA_START_URL = "org.chromium.velo.START_URL";
    private static final String DEFAULT_START_URL = "about:blank";

    private VeloRuntime mRuntime;
    private String mStartUrl;
    private TextView mStatus;
    private boolean mBrowserStarted;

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

        VeloLog.i(TAG, "[velo.chromium] starting browser process...");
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
                                // 此时 native 日志 sink 已就绪，启动 Java 日志线程；
                                // 之前排队的日志会在这时补发。
                                VeloLog.initialize();
                                VeloLog.i(TAG, "[velo.chromium] browser process started");
                                mBrowserStarted = true;
                                mRuntime = new VeloRuntime(VeloActivity.this);
                                mRuntime.start();
                                appendStatus("[velo.chromium] browser started; creating WebContents...");
                                VeloActivityJni.get().createWebContents(VeloActivity.this);
                            }

                            @Override
                            public void onFailure() {
                                VeloLog.e(TAG, "[velo.chromium] browser startup FAILED");
                                appendStatus("[velo.chromium] browser startup FAILED");
                            }
                        });
    }

    /** Called from native once a WebContents exists; runs on the UI thread. */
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
                    VeloActivityJni.get().loadUrl(VeloActivity.this, mStartUrl);
                });
    }

    @Override
    public void onEvent(final String type, final String payload) {
        VeloLog.i(TAG, "[velo.chromium] event: " + type + " " + payload);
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
        VeloLog.i(TAG, line);
        if (mStatus != null) {
            mStatus.setText(line + "\n" + mStatus.getText());
        }
    }

    @NativeMethods
    interface Natives {
        void createWebContents(VeloActivity activity);

        void loadUrl(VeloActivity activity, String url);
    }
}
