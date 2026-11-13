// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Application;
import android.content.Context;

import org.chromium.base.ApplicationStatus;
import org.chromium.base.CommandLine;
import org.chromium.base.ContextUtils;
import org.chromium.base.PathUtils;
import org.chromium.base.library_loader.LibraryLoader;
import org.chromium.base.library_loader.LibraryProcessType;
import org.chromium.ui.base.ResourceBundle;

/**
 * Application entry point. Runs in every process of the APK; must configure the
 * library process type before the native library is loaded.
 */
public class VeloApplication extends Application {
    static final String PRIVATE_DATA_DIRECTORY_SUFFIX = "velo";

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);
        boolean isBrowserProcess = !ContextUtils.getProcessName().contains(":");
        ContextUtils.initApplicationContext(this);
        ResourceBundle.setNoAvailableLocalePaks();
        LibraryLoader.getInstance()
                .setLibraryProcessType(
                        isBrowserProcess
                                ? LibraryProcessType.PROCESS_BROWSER
                                : LibraryProcessType.PROCESS_CHILD);
        // 所有进程都要设置，否则子进程里任何 PathService 访问都会触发
        // "setDataDirectorySuffix must be called first" 断言。
        PathUtils.setPrivateDataDirectorySuffix(PRIVATE_DATA_DIRECTORY_SUFFIX);
        if (isBrowserProcess) {
            ApplicationStatus.initialize(this);
        }
    }

    /** Must be called before the native library is loaded. */
    public void initCommandLine() {
        if (!CommandLine.isInitialized()) {
            CommandLine.init(null);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        // Java 日志只在浏览器进程落盘；子进程（renderer/gpu）不跑 VeloLog。
        if (!ContextUtils.getProcessName().contains(":")) {
            VeloLog.initialize(this);
        }
    }
}
