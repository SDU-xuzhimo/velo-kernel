// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Application;
import android.content.Context;

import java.util.concurrent.CopyOnWriteArrayList;

import org.chromium.base.ApplicationStatus;
import org.chromium.base.CommandLine;
import org.chromium.base.ContextUtils;
import org.chromium.base.PathUtils;
import org.chromium.base.library_loader.LibraryLoader;
import org.chromium.base.library_loader.LibraryProcessType;
import org.chromium.content_public.browser.BrowserStartupController;
import org.chromium.ui.base.ResourceBundle;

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
    private String mDeviceId;
    private String mLastAuthStatePayload = "";
    private String mLastAuthUserJson = "";
    private String mLastRoomChannelsJson = "";
    private String mLastOpenedChannelJson = "";
    private boolean mAuthDebugCommandExecuted;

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
        LibraryLoader.getInstance().ensureInitialized();
        startBrowserProcesses();
    }

    /** Must be called before the native library is loaded. */
    public void initCommandLine() {
        if (!CommandLine.isInitialized()) {
            CommandLine.init(null);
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
                                mRuntime.start();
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
                mLastRoomChannelsJson = "";
                mLastOpenedChannelJson = "";
            }
        } else if ("auth.user".equals(type)) {
            mLastAuthUserJson = payload;
        } else if ("room.channels".equals(type)) {
            mLastRoomChannelsJson = payload;
        } else if ("chat.channel.opened".equals(type)) {
            mLastOpenedChannelJson = payload;
        } else if ("chat.channel.closed".equals(type)) {
            mLastOpenedChannelJson = "";
        }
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
