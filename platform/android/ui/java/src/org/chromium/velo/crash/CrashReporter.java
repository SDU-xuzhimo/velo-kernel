// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.crash;

import android.content.Context;
import android.os.Build;
import android.util.Log;

import org.chromium.base.ContextUtils;
import org.chromium.velo.VeloLog;

import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** Installs the Java uncaught-exception hook and persists a crash package. */
public final class CrashReporter implements Thread.UncaughtExceptionHandler {
    private static final String TAG = "Velo";
    private static volatile CrashReporter sInstance;

    private final File mPendingDir;
    private final String mProcessName;
    private final Thread.UncaughtExceptionHandler mParent;
    private boolean mHandling;

    private CrashReporter(Context context, Thread.UncaughtExceptionHandler parent) {
        mPendingDir = CrashReport.pendingDir(context.getFilesDir());
        mProcessName = currentProcessName();
        mParent = parent;
    }

    public static void install(Context context) {
        if (sInstance != null) {
            return;
        }
        synchronized (CrashReporter.class) {
            if (sInstance != null) {
                return;
            }
            CrashReporter reporter =
                    new CrashReporter(
                            context, Thread.getDefaultUncaughtExceptionHandler());
            sInstance = reporter;
            Thread.setDefaultUncaughtExceptionHandler(reporter);
            VeloLog.i(TAG, "[velo.crash] Java crash reporter installed");
        }
    }

    @Override
    public void uncaughtException(Thread thread, Throwable throwable) {
        if (!mHandling) {
            mHandling = true;
            try {
                handleCrash(thread, throwable);
            } catch (Throwable ignored) {
                // Never let crash reporting mask the original crash.
            }
        }
        if (mParent != null) {
            mParent.uncaughtException(thread, throwable);
        }
    }

    private void handleCrash(Thread thread, Throwable throwable) {
        final long now = System.currentTimeMillis();
        final String stack = stackTrace(throwable);
        final String signature = signature(throwable);
        final String threadName = thread == null ? "unknown" : thread.getName();

        // 先同步写日志，再做可能失败/耗时的整线程转储和 zip。
        VeloLog.crash(
                TAG,
                "onCrashHappen kind=java time_ms="
                        + now
                        + " time="
                        + formatTime(now)
                        + " process="
                        + mProcessName
                        + " thread="
                        + threadName
                        + " exception="
                        + (throwable == null ? "unknown" : throwable.getClass().getName())
                        + "\n"
                        + stack);

        final String allThreads = allThreadStacks();
        JSONObject json =
                CrashReport.baseMetadata(now, "java", mProcessName);
        try {
            json.put("thread", threadName);
            json.put("exception", throwable == null ? "" : throwable.getClass().getName());
            json.put("message", throwable == null ? "" : String.valueOf(throwable.getMessage()));
            json.put("signature", signature);
            json.put("stack", stack);
        } catch (Exception ignored) {
        }

        writePackage(json, stack, allThreads, now);
    }

    private void writePackage(
            JSONObject json, String stack, String allThreads, long timestampMs) {
        if (!mPendingDir.exists() && !mPendingDir.mkdirs()) {
            return;
        }
        String name = "sktalk-crash-java-" + timestampMs + "-"
                + UUID.randomUUID().toString().substring(0, 8) + ".zip";
        File target = new File(mPendingDir, name);
        File tmp = new File(mPendingDir, name + ".tmp");
        String username = currentUsername();
        try (ZipOutputStream output =
                new ZipOutputStream(new FileOutputStream(tmp))) {
            put(output, CrashReport.METADATA_FILE,
                    json.toString().getBytes(StandardCharsets.UTF_8));
            put(output, CrashReport.JAVA_STACK_FILE, stack.getBytes(StandardCharsets.UTF_8));
            put(output, "threads.txt", allThreads.getBytes(StandardCharsets.UTF_8));
            put(output, CrashReport.DEVICE_FILE,
                    CrashReport.deviceText(mProcessName, username)
                            .getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.w(TAG, "[velo.crash] write java crash package failed: " + e);
            tmp.delete();
            return;
        }
        if (!tmp.renameTo(target)) {
            tmp.delete();
            return;
        }
        pruneOldPackages();
    }

    private static void put(ZipOutputStream output, String name, byte[] data)
            throws Exception {
        output.putNextEntry(new ZipEntry(name));
        output.write(data);
        output.closeEntry();
    }

    private void pruneOldPackages() {
        File[] files = mPendingDir.listFiles((dir, name) -> name.endsWith(".zip"));
        if (files == null || files.length <= 20) {
            return;
        }
        java.util.Arrays.sort(files, java.util.Comparator.comparingLong(File::lastModified));
        for (int i = 0; i < files.length - 20; i++) {
            files[i].delete();
        }
    }

    private static String stackTrace(Throwable throwable) {
        if (throwable == null) {
            return "unknown crash: throwable is null";
        }
        StringWriter writer = new StringWriter();
        throwable.printStackTrace(new PrintWriter(writer));
        return writer.toString();
    }

    private static String allThreadStacks() {
        StringBuilder result = new StringBuilder();
        for (Map.Entry<Thread, StackTraceElement[]> entry :
                Thread.getAllStackTraces().entrySet()) {
            Thread thread = entry.getKey();
            result.append("\"")
                    .append(thread.getName())
                    .append("\" id=")
                    .append(thread.getId())
                    .append(" state=")
                    .append(thread.getState())
                    .append('\n');
            for (StackTraceElement frame : entry.getValue()) {
                result.append("    at ").append(frame).append('\n');
            }
            result.append('\n');
        }
        return result.toString();
    }

    private static String signature(Throwable throwable) {
        if (throwable == null) {
            return "unknown";
        }
        StackTraceElement[] frames = throwable.getStackTrace();
        String best = frames != null && frames.length > 0 ? frames[0].toString() : "";
        if (frames != null) {
            for (StackTraceElement frame : frames) {
                if (frame.getClassName().startsWith("org.chromium.velo")) {
                    best = frame.toString();
                    break;
                }
            }
        }
        return throwable.getClass().getName() + "@" + best;
    }

    private static String currentProcessName() {
        String name = ContextUtils.getProcessName();
        if (name != null && !name.isEmpty()) {
            return name;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            name = android.app.Application.getProcessName();
            if (name != null && !name.isEmpty()) {
                return name;
            }
        }
        return "browser";
    }

    private static String currentUsername() {
        try {
            Context context = ContextUtils.getApplicationContext();
            if (context instanceof org.chromium.velo.VeloApplication) {
                String payload = ((org.chromium.velo.VeloApplication) context).getLastAuthUserJson();
                if (payload != null && !payload.isEmpty()) {
                    return new JSONObject(payload).optString("username", "");
                }
            }
        } catch (Throwable ignored) {
        }
        return "";
    }

    private static String formatTime(long timeMs) {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS Z", Locale.US)
                .format(new Date(timeMs));
    }
}
