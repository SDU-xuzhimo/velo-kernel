// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.os.Process;
import android.util.Log;

import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import java.util.ArrayDeque;

/**
 * Velo 统一日志门面（Java 侧）。
 *
 * <p>Logcat 直接输出（tag "velo"）；文件日志通过后台线程批量交给 native 的
 * VeloLogger，最终和 native 日志写进同一个 browser-&lt;pid&gt;.log。
 */
@JNINamespace("velo")
public final class VeloLog {
    private static final String LOGCAT_TAG = "velo";
    private static final int LOGCAT_MIN_PRIORITY = Log.DEBUG;
    private static final int FILE_MIN_PRIORITY = Log.INFO;
    private static final int MAX_PENDING = 10000;

    private static final Object LOCK = new Object();
    private static final ArrayDeque<PendingRecord> QUEUE = new ArrayDeque<>();
    private static Thread sWorker;

    private VeloLog() {}

    /**
     * 在 native 库加载完成后调用（浏览器进程）。幂等。
     * 调用前产生的日志会先进入队列，初始化后由后台线程补发。
     */
    public static void initialize() {
        synchronized (LOCK) {
            if (sWorker != null) return;
            sWorker = new Thread(VeloLog::runWorker, "velo-vlog-jni");
            sWorker.setDaemon(true);
            sWorker.start();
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

        // Logcat：统一 tag "velo"，便于 tag:velo 过滤。
        if (priority >= LOGCAT_MIN_PRIORITY) {
            Log.println(priority, LOGCAT_TAG, "[" + module + "] " + body);
        }

        if (priority < FILE_MIN_PRIORITY) return;

        synchronized (LOCK) {
            if (QUEUE.size() >= MAX_PENDING) {
                return;  // 丢弃，不阻塞业务线程。
            }
            QUEUE.addLast(
                    new PendingRecord(
                            priority, module, body, System.currentTimeMillis(),
                            Process.myTid()));
            LOCK.notifyAll();
        }
    }

    private static void runWorker() {
        while (true) {
            PendingRecord record;
            synchronized (LOCK) {
                while (QUEUE.isEmpty()) {
                    try {
                        LOCK.wait();
                    } catch (InterruptedException e) {
                        return;
                    }
                }
                record = QUEUE.pollFirst();
            }
            VeloLogJni.get()
                    .append(
                            record.priority,
                            record.module,
                            record.message,
                            record.timestampMs,
                            record.tid);
        }
    }

    private static final class PendingRecord {
        final int priority;
        final String module;
        final String message;
        final long timestampMs;
        final int tid;

        PendingRecord(int priority, String module, String message, long timestampMs, int tid) {
            this.priority = priority;
            this.module = module;
            this.message = message;
            this.timestampMs = timestampMs;
            this.tid = tid;
        }
    }

    @NativeMethods
    interface Natives {
        void append(int priority, String module, String message, long timestampMs, int tid);
    }
}
