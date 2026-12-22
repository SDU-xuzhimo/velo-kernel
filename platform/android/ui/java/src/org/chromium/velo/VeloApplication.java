// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Activity;
import android.app.Application;
import android.content.ComponentCallbacks2;
import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;

import java.util.concurrent.CopyOnWriteArrayList;

import org.chromium.base.ApplicationStatus;
import org.chromium.base.CommandLine;
import org.chromium.base.ContextUtils;
import org.chromium.base.PathUtils;
import org.chromium.base.library_loader.LibraryLoader;
import org.chromium.base.library_loader.LibraryProcessType;
import org.chromium.content_public.browser.BrowserStartupController;
import org.chromium.ui.base.ResourceBundle;
import org.chromium.velo.crash.CrashReporter;
import org.chromium.velo.crash.CrashUploader;
import org.chromium.velo.ui.home.AvatarCache;
import org.chromium.velo.ui.home.ThumbnailCache;
import org.chromium.velo.voice.VoiceCallController;

/**
 * Application entry point. Runs in every process of the APK; must configure the
 * library process type before the native library is loaded.
 *
 * <p>浏览器进程在这里完成 Chromium 与 Velo Runtime 的初始化，Runtime 的生命周期
 * 跟随进程而不是 Activity，因此 Activity 重建不会丢失登录态/业务状态。
 */
public class VeloApplication extends Application implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";
    private static final String PRIVATE_DATA_DIRECTORY_SUFFIX = "velo";

    private boolean mIsBrowserProcess;
    private VeloRuntime mRuntime;
    private CrashUploader mCrashUploader;
    private String mDeviceId;
    private String mLastAuthStatePayload = "";
    private String mLastAuthUserJson = "";
    private String mLastSignalingStateJson = "";
    private String mLastRoomStateJson = "";
    private String mLastRoomChannelsJson = "";
    private String mLastOpenedChannelJson = "";
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private ConnectivityManager mConnectivityManager;
    private ConnectivityManager.NetworkCallback mNetworkCallback;
    private VoiceCallController mVoiceCallController;
    private boolean mNetworkAvailable = true;
    private boolean mAuthDebugCommandExecuted;
    private int mStartedActivities;

    private final CopyOnWriteArrayList<Runnable> mRuntimeReadyCallbacks =
            new CopyOnWriteArrayList<>();
    private final CopyOnWriteArrayList<VeloRuntime.EventListener> mEventListeners =
            new CopyOnWriteArrayList<>();

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        mIsBrowserProcess = !ContextUtils.getProcessName().contains(":");
        ContextUtils.initApplicationContext(this);
        ResourceBundle.setNoAvailableLocalePaks();
        LibraryLoader.getInstance()
                .setLibraryProcessType(
                        mIsBrowserProcess
                                ? LibraryProcessType.PROCESS_BROWSER
                                : LibraryProcessType.PROCESS_CHILD);
        // 所有进程都要设置，否则子进程里任何 PathService 访问都会触发
        // "setDataDirectorySuffix must be called first" 断言。
        PathUtils.setPrivateDataDirectorySuffix(PRIVATE_DATA_DIRECTORY_SUFFIX);
        if (mIsBrowserProcess) {
            ApplicationStatus.initialize(this);
        }
        CrashReporter.install(this);
    }

    @Override
    public void onCreate() {
        super.onCreate();
        if (!mIsBrowserProcess) {
            return;
        }
        VeloLog.i(TAG, "[velo.chromium] VeloApplication.onCreate");
        mDeviceId = DeviceInfo.getOrCreateDeviceId(this);
        VeloLog.i(
                TAG,
                "[velo.auth] device: "
                        + DeviceInfo.getDeviceName()
                        + " platform="
                        + DeviceInfo.getPlatform());
        initCommandLine();
        MessageNotifier.initialize(this);
        mVoiceCallController = new VoiceCallController(this);
        mVoiceCallController.initialize();
        addEventListener(mVoiceCallController);
        registerActivityLifecycleCallbacks(
                new Application.ActivityLifecycleCallbacks() {
                    @Override
                    public void onActivityCreated(Activity activity, Bundle bundle) {}

                    @Override
                    public void onActivityStarted(Activity activity) {
                        mStartedActivities++;
                    }

                    @Override
                    public void onActivityResumed(Activity activity) {
                        if (mRuntime != null) {
                            mRuntime.onAppForeground();
                        }
                        if (mVoiceCallController != null) {
                            mVoiceCallController.onAppForeground();
                        }
                    }

                    @Override
                    public void onActivityPaused(Activity activity) {}

                    @Override
                    public void onActivityStopped(Activity activity) {
                        if (mStartedActivities > 0) {
                            mStartedActivities--;
                        }
                    }

                    @Override
                    public void onActivitySaveInstanceState(Activity activity, Bundle bundle) {}

                    @Override
                    public void onActivityDestroyed(Activity activity) {}
                });
        startNetworkMonitor();
        LibraryLoader.getInstance().ensureInitialized();
        // WebRTC 的 Android AudioDeviceModule 通过 org.webrtc.ContextUtils
        // 获取 application context；必须在首次语音加入前初始化。
        org.webrtc.ContextUtils.initialize(this);
        startBrowserProcesses();
    }

    /** App 是否有可见 Activity；用于决定显示本地通知还是只更新未读 badge。 */
    public boolean isAppForeground() {
        return mStartedActivities > 0;
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        if (level >= ComponentCallbacks2.TRIM_MEMORY_RUNNING_LOW) {
            AvatarCache.clear();
            ThumbnailCache.clear();
        }
    }

    /** Must be called before the native library is loaded. */
    public void initCommandLine() {
        if (!CommandLine.isInitialized()) {
            CommandLine.init(null);
        }
    }

    private void startNetworkMonitor() {
        mConnectivityManager =
                (ConnectivityManager) getSystemService(Context.CONNECTIVITY_SERVICE);
        if (mConnectivityManager == null) {
            return;
        }
        updateNetworkState();
        mNetworkCallback =
                new ConnectivityManager.NetworkCallback() {
                    @Override
                    public void onAvailable(Network network) {
                        updateNetworkState();
                    }

                    @Override
                    public void onLost(Network network) {
                        updateNetworkState();
                    }

                    @Override
                    public void onCapabilitiesChanged(
                            Network network, NetworkCapabilities capabilities) {
                        updateNetworkState();
                    }
                };
        try {
            mConnectivityManager.registerDefaultNetworkCallback(mNetworkCallback);
        } catch (RuntimeException e) {
            VeloLog.w(TAG, "[velo.net] register network callback failed");
        }
    }

    private void updateNetworkState() {
        if (mConnectivityManager == null) {
            return;
        }
        Network network = mConnectivityManager.getActiveNetwork();
        NetworkCapabilities capabilities =
                network == null ? null : mConnectivityManager.getNetworkCapabilities(network);
        boolean available =
                capabilities != null
                        && capabilities.hasCapability(
                                NetworkCapabilities.NET_CAPABILITY_INTERNET);
        mMainHandler.post(() -> applyNetworkState(available));
    }

    private void applyNetworkState(boolean available) {
        if (available == mNetworkAvailable) {
            return;
        }
        mNetworkAvailable = available;
        VeloLog.i(TAG, "[velo.net] available=" + available);
        if (mRuntime != null) {
            mRuntime.onNetworkChanged(available);
        }
    }

    private void startBrowserProcesses() {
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
                                // native 日志 sink 已就绪，启动 Java 日志线程。
                                VeloLog.initialize();
                                VeloLog.i(TAG, "[velo.chromium] browser process started");
                                mRuntime = new VeloRuntime(getFilesDir().getAbsolutePath());
                                mRuntime.addEventListener(VeloApplication.this);
                                mRuntime.onNetworkChanged(mNetworkAvailable);
                                mRuntime.start();
                                mCrashUploader = new CrashUploader(VeloApplication.this);
                                mCrashUploader.setRuntime(mRuntime);
                                // 启动恢复：读取本地凭证并用服务端校验。
                                mRuntime.restoreSession();
                                VeloLog.i(
                                        TAG,
                                        "[velo.chromium] runtime started; state="
                                                + mRuntime.getState());
                                notifyRuntimeReady();
                            }

                            @Override
                            public void onFailure() {
                                VeloLog.e(TAG, "[velo.chromium] browser startup FAILED");
                            }
                        });
    }

    /** Runtime 就绪后回调；已就绪时立即执行。 */
    public void addRuntimeReadyCallback(Runnable callback) {
        if (callback == null) {
            return;
        }
        if (mRuntime != null) {
            callback.run();
            return;
        }
        mRuntimeReadyCallbacks.addIfAbsent(callback);
    }

    public void removeRuntimeReadyCallback(Runnable callback) {
        mRuntimeReadyCallbacks.remove(callback);
    }

    private void notifyRuntimeReady() {
        while (!mRuntimeReadyCallbacks.isEmpty()) {
            mRuntimeReadyCallbacks.remove(0).run();
        }
    }

    /** 进程级 Runtime；浏览器进程启动完成前可能为 null。 */
    public VeloRuntime getRuntime() {
        return mRuntime;
    }

    public VoiceCallController getVoiceCallController() {
        return mVoiceCallController;
    }

    /** 向 Java 侧事件监听者派发本地平台事件（例如音频路由变化）。 */
    public void dispatchLocalEvent(String type, String payload) {
        for (VeloRuntime.EventListener listener : mEventListeners) {
            listener.onEvent(type, payload);
        }
    }

    /** 注册业务/UI 事件监听者，可早于 Runtime 创建。 */
    public void addEventListener(VeloRuntime.EventListener listener) {
        if (listener != null) {
            mEventListeners.addIfAbsent(listener);
        }
    }

    public void removeEventListener(VeloRuntime.EventListener listener) {
        mEventListeners.remove(listener);
    }

    @Override
    public void onEvent(String type, String payload) {
        // Activity 可能在恢复流程之后才创建；缓存最近一次认证事件供 UI 恢复。
        if ("auth.state".equals(type)) {
            mLastAuthStatePayload = payload;
            if (payload != null && payload.contains("\"state\":\"logged_out\"")) {
                mLastRoomStateJson = "";
                mLastRoomChannelsJson = "";
                mLastOpenedChannelJson = "";
                AvatarCache.clear();
                ThumbnailCache.clear();
            } else if (payload != null && payload.contains("\"state\":\"logged_in\"")) {
                mLastSignalingStateJson = "";
            }
        } else if ("signaling.state".equals(type)) {
            mLastSignalingStateJson = payload;
        } else if ("auth.user".equals(type)) {
            mLastAuthUserJson = payload;
        } else if ("room.state".equals(type)) {
            mLastRoomStateJson = payload;
        } else if ("room.channels".equals(type)) {
            mLastRoomChannelsJson = payload;
        } else if ("chat.channel.opened".equals(type)) {
            mLastOpenedChannelJson = payload;
        } else if ("chat.channel.closed".equals(type)) {
            mLastOpenedChannelJson = "";
        }
        MessageNotifier.onEvent(this, type, payload, isAppForeground());
        for (VeloRuntime.EventListener listener : mEventListeners) {
            listener.onEvent(type, payload);
        }
    }

    public String getLastAuthStatePayload() {
        return mLastAuthStatePayload;
    }

    public String getLastAuthUserJson() {
        return mLastAuthUserJson;
    }

    public String getLastSignalingStateJson() {
        return mLastSignalingStateJson;
    }

    public String getLastRoomStateJson() {
        return mLastRoomStateJson;
    }

    public String getLastRoomChannelsJson() {
        return mLastRoomChannelsJson;
    }

    public String getLastOpenedChannelJson() {
        return mLastOpenedChannelJson;
    }

    /** 调试命令每个进程只执行一次，避免 Activity 重建时重复登录。 */
    public boolean hasAuthDebugCommandExecuted() {
        return mAuthDebugCommandExecuted;
    }

    public void markAuthDebugCommandExecuted() {
        mAuthDebugCommandExecuted = true;
    }

    /** 每个 App 安装实例固定不变的设备 ID（非机密，可与登录态解耦）。 */
    public String getVeloDeviceId() {
        if (mDeviceId == null) {
            mDeviceId = DeviceInfo.getOrCreateDeviceId(this);
        }
        return mDeviceId;
    }
}
