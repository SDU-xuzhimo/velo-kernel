// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.content.Context;
import android.util.Log;

/**
 * Velo 统一日志门面（Java 侧）。
 *
 * <p>同时输出到 Logcat 和本地文件（java-main.log）。文件写入在独立后台线程，
 * 不阻塞调用线程；与 native 的 browser-&lt;pid&gt;.log 分开存放。
 */
public final class VeloLog {
    private static final String LOGCAT_TAG = "velo";
    private static final int LOGCAT_MIN_PRIORITY = Log.DEBUG;
    private static final int FILE_MIN_PRIORITY = Log.INFO;

    private static volatile VeloFileSink sFileSink;
    private static volatile boolean sInitialized;

    private VeloLog() {}

    /** 在浏览器进程、Application 启动时调用。幂等。 */
    public static void initialize(Context context) {
        if (sInitialized) return;
        synchronized (VeloLog.class) {
            if (sInitialized) return;
            // 与 native 的 DIR_ANDROID_APP_DATA 对齐：
            // <data>/app_velo/velo/diagnostics/logs
            java.io.File logDir =
                    new java.io.File(
                            context.getDir(
                                    VeloApplication.PRIVATE_DATA_DIRECTORY_SUFFIX,
                                    Context.MODE_PRIVATE),
                            "velo/diagnostics/logs");
            sFileSink = new VeloFileSink(logDir, "java-main");
            sInitialized = true;
        }
    }

    public static void d(String module, String msg) {
        log(Log.DEBUG, module, msg, null);
    }

    public static void i(String module, String msg) {
        log(Log.INFO, module, msg, null);
    }

    public static void w(String module, String msg) {
        log(Log.WARN, module, msg, null);
    }

    public static void e(String module, String msg) {
        log(Log.ERROR, module, msg, null);
    }

    public static void e(String module, String msg, Throwable t) {
        log(Log.ERROR, module, msg, t);
    }

    private static void log(int priority, String module, String msg, Throwable t) {
        String body = msg;
        if (t != null) {
            body += "\n" + Log.getStackTraceString(t);
        }

        // Logcat：统一 tag 为 "velo"，module 放在消息前缀里，便于 tag:velo 过滤。
        if (priority >= LOGCAT_MIN_PRIORITY) {
            Log.println(priority, LOGCAT_TAG, "[" + module + "] " + body);
        }

        // 文件：独立 java-main.log，由后台线程写。
        VeloFileSink sink = sFileSink;
        if (sink != null && priority >= FILE_MIN_PRIORITY) {
            sink.write(priority, module, body);
        }
    }
}
