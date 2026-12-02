// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.os.Process;
import android.util.Base64;
import android.util.Log;

import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;

/**
 * Velo 统一日志门面（Java 侧）。
 *
 * <p>Logcat 直接输出（tag "velo"）；文件日志先进入有界队列，由后台线程
 * <b>按批</b>序列化后一次 JNI 交给 native 的 VeloLogger，最终和 native 日志
 * 写进同一个 browser-&lt;pid&gt;.log。
 */
@JNINamespace("velo")
public final class VeloLog {
    private static final String LOGCAT_TAG = "velo";
    private static final int LOGCAT_MIN_PRIORITY = Log.DEBUG;
    private static final int FILE_MIN_PRIORITY = Log.INFO;
    private static final int MAX_PENDING = 10000;
    private static final int MAX_BATCH = 64;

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

    /**
     * 崩溃路径专用：同步写入 native 日志文件。
     *
     * <p>普通日志走异步队列，进程即将退出时可能来不及落盘。这里直接走 JNI
     * 的同步写入，保证 onCrashHappen 一定进入文件日志。native 尚未加载时静默失败。
     */
    public static void crash(String module, String msg) {
        Log.println(Log.ASSERT, LOGCAT_TAG, "[" + module + "] " + msg);
        try {
            VeloLogJni.get().appendCrashSync(module, msg);
        } catch (Throwable ignored) {
            // 崩溃现场不能因为日志写入失败而再次抛异常。
        }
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
            String batch;
            synchronized (LOCK) {
                while (QUEUE.isEmpty()) {
                    try {
                        LOCK.wait();
                    } catch (InterruptedException e) {
                        return;
                    }
                }
                StringBuilder sb = new StringBuilder();
                int count = 0;
                while (count < MAX_BATCH && !QUEUE.isEmpty()) {
                    appendEncoded(sb, QUEUE.pollFirst());
                    count++;
                }
                batch = sb.toString();
            }
            if (!batch.isEmpty()) {
                VeloLogJni.get().appendBatch(batch);
            }
        }
    }

    // 每条记录：<priority>\t<tid>\t<timestamp_ms>\t<base64(module)>\t<base64(message)>
    // 记录之间用 '\n'。内容 base64 后不会包含 \t/\n，解析安全。
    private static void appendEncoded(StringBuilder sb, PendingRecord r) {
        sb.append(r.priority)
                .append('\t')
                .append(r.tid)
                .append('\t')
                .append(r.timestampMs)
                .append('\t')
                .append(base64(r.module))
                .append('\t')
                .append(base64(r.message))
                .append('\n');
    }

    private static String base64(String value) {
        return Base64.encodeToString(
                value.getBytes(StandardCharsets.UTF_8), Base64.NO_WRAP);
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
        void appendBatch(String batch);
        void appendCrashSync(String module, String message);
    }
}
