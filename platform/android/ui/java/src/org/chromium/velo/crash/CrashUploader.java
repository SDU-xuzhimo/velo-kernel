// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.crash;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Comparator;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/**
 * Packages Crashpad minidumps and uploads queued crash reports after the app
 * starts. A crash never uploads in-place; the process may be dying.
 */
public final class CrashUploader implements VeloRuntime.EventListener {
    private static final String TAG = "Velo";
    private static final long MAX_LOG_TAIL = 512 * 1024;
    private static final long RETRY_DELAY_MS = 5 * 60 * 1000L;
    private static final long UPLOADED_RETENTION_MS = 7 * 24 * 60 * 60 * 1000L;
    private static final int MAX_UPLOADED_FILES = 50;

    private final File mPendingDir;
    private final File mUploadedDir;
    private final File mCrashpadPendingDir;
    private final File mLogDir;
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService mExecutor = Executors.newSingleThreadExecutor();

    private VeloRuntime mRuntime;
    private boolean mStarted;
    private boolean mBusy;
    private long mUploadId;
    private File mCurrentFile;
    private JSONObject mCurrentMetadata;

    public CrashUploader(Context context) {
        mPendingDir = CrashReport.pendingDir(context.getFilesDir());
        mUploadedDir = CrashReport.uploadedDir(context.getFilesDir());
        mCrashpadPendingDir = CrashReport.crashpadPendingDir(context.getDataDir());
        mLogDir = new File(context.getDataDir(), "app_velo/velo/diagnostics/logs");
    }

    public void setRuntime(VeloRuntime runtime) {
        mRuntime = runtime;
        if (runtime != null) {
            runtime.addEventListener(this);
        }
        schedule(1000);
    }

    public void shutdown() {
        if (mRuntime != null) {
            mRuntime.removeEventListener(this);
        }
        mExecutor.shutdownNow();
    }

    @Override
    public void onEvent(String type, String payload) {
        if ("auth.state".equals(type)) {
            if (payload != null && payload.contains("\"state\":\"logged_in\"")) {
                schedule(1000);
            }
            return;
        }
        if ("upload.completed".equals(type)) {
            handleUploadCompleted(payload);
            return;
        }
        if ("upload.failed".equals(type)) {
            if (isCurrentUpload(payload)) {
                finish(false);
            }
            return;
        }
        if ("support.crash.uploaded".equals(type)) {
            if (isCurrentUpload(payload)) {
                finish(true);
            }
            return;
        }
        if ("support.crash.error".equals(type)) {
            if (isCurrentUpload(payload)) {
                finish(false);
            }
        }
    }

    private void schedule(long delayMs) {
        if (mStarted) {
            return;
        }
        mStarted = true;
        mMainHandler.postDelayed(this::drain, delayMs);
    }

    private void drain() {
        mStarted = false;
        if (mBusy || mRuntime == null) {
            return;
        }
        mExecutor.execute(
                () -> {
                    cleanupUploaded();
                    packageNativeCrashes();
                    File next = nextPendingPackage();
                    if (next == null) {
                        return;
                    }
                    JSONObject metadata = readMetadata(next);
                    mMainHandler.post(() -> upload(next, metadata));
                });
    }

    private void upload(File file, JSONObject metadata) {
        if (mBusy || mRuntime == null) {
            return;
        }
        mBusy = true;
        mCurrentFile = file;
        mCurrentMetadata = metadata;
        mUploadId =
                mRuntime.startUpload(
                        file.getAbsolutePath(),
                        file.getName(),
                        "application/zip",
                        /* sha256= */ "",
                        file.length());
        if (mUploadId <= 0) {
            finish(false);
        }
    }

    private void handleUploadCompleted(String payload) {
        if (!isCurrentUpload(payload) || mRuntime == null || mCurrentMetadata == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            JSONObject file = root.optJSONObject("file");
            String fileId = file == null ? "" : file.optString("id", "");
            if (fileId.isEmpty()) {
                finish(false);
                return;
            }
            mRuntime.submitSupportCrash(
                    fileId,
                    CrashReport.safeString(mCurrentMetadata, "kind"),
                    CrashReport.safeString(mCurrentMetadata, "app_version"),
                    CrashReport.safeString(mCurrentMetadata, "platform"),
                    CrashReport.safeString(mCurrentMetadata, "device"),
                    CrashReport.safeString(mCurrentMetadata, "process"),
                    CrashReport.safeLong(mCurrentMetadata, "timestamp_ms", 0),
                    CrashReport.safeString(mCurrentMetadata, "signature"));
        } catch (Exception e) {
            finish(false);
        }
    }

    private boolean isCurrentUpload(String payload) {
        if (mUploadId <= 0 || payload == null) {
            return false;
        }
        try {
            JSONObject json = new JSONObject(payload);
            if (json.has("upload_id")) {
                return (long) json.optDouble("upload_id", 0) == mUploadId;
            }
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    private void finish(boolean success) {
        File file = mCurrentFile;
        mBusy = false;
        mUploadId = 0;
        mCurrentFile = null;
        mCurrentMetadata = null;
        if (success && file != null) {
            if (!mUploadedDir.exists()) {
                mUploadedDir.mkdirs();
            }
            File moved = new File(mUploadedDir, file.getName());
            if (!file.renameTo(moved)) {
                file.delete();
            }
            schedule(500);
        } else if (file != null) {
            mMainHandler.postDelayed(this::drain, RETRY_DELAY_MS);
        }
    }

    private void cleanupUploaded() {
        File[] files =
                mUploadedDir.listFiles(
                        (dir, name) -> name.startsWith("sktalk-crash-") && name.endsWith(".zip"));
        if (files == null || files.length == 0) {
            return;
        }
        Arrays.sort(files, Comparator.comparingLong(File::lastModified));
        long cutoff = System.currentTimeMillis() - UPLOADED_RETENTION_MS;
        int excess = Math.max(0, files.length - MAX_UPLOADED_FILES);
        for (int i = 0; i < files.length; i++) {
            if (i < excess || files[i].lastModified() < cutoff) {
                files[i].delete();
            }
        }
    }

    private File nextPendingPackage() {
        if (!mPendingDir.exists()) {
            return null;
        }
        File[] files =
                mPendingDir.listFiles(
                        (dir, name) -> name.startsWith("sktalk-crash-") && name.endsWith(".zip"));
        if (files == null || files.length == 0) {
            return null;
        }
        Arrays.sort(files, Comparator.comparingLong(File::lastModified));
        return files[0];
    }

    private JSONObject readMetadata(File zip) {
        try (ZipInputStream input = new ZipInputStream(new FileInputStream(zip))) {
            ZipEntry entry;
            while ((entry = input.getNextEntry()) != null) {
                if (!CrashReport.METADATA_FILE.equals(entry.getName())) {
                    continue;
                }
                byte[] data = readAll(input);
                return new JSONObject(new String(data, StandardCharsets.UTF_8));
            }
        } catch (Exception e) {
            VeloLog.w(TAG, "[velo.crash] read crash metadata failed: " + e);
        }
        return CrashReport.baseMetadata(zip.lastModified(), "unknown", "browser");
    }

    private void packageNativeCrashes() {
        if (!mCrashpadPendingDir.exists()) {
            return;
        }
        File[] dumps =
                mCrashpadPendingDir.listFiles((dir, name) -> name.endsWith(".dmp"));
        if (dumps == null || dumps.length == 0) {
            return;
        }
        Arrays.sort(dumps, Comparator.comparingLong(File::lastModified));
        for (File dump : dumps) {
            if (packageNativeCrash(dump)) {
                File meta = new File(dump.getPath().replaceFirst("\\.dmp$", ".meta"));
                meta.delete();
                dump.delete();
            }
        }
    }

    private boolean packageNativeCrash(File dump) {
        long timestamp = dump.lastModified();
        String name = "sktalk-crash-native-" + timestamp + "-"
                + dump.getName().replaceFirst("\\.dmp$", "") + ".zip";
        File target = new File(mPendingDir, name);
        if (target.exists()) {
            return true;
        }
        if (!mPendingDir.exists() && !mPendingDir.mkdirs()) {
            return false;
        }
        File tmp = new File(mPendingDir, name + ".tmp");
        JSONObject json = CrashReport.baseMetadata(timestamp, "native", "browser");
        try {
            json.put("signature", "native@" + dump.getName());
        } catch (Exception ignored) {
        }
        try (ZipOutputStream output = new ZipOutputStream(new FileOutputStream(tmp))) {
            put(output, CrashReport.METADATA_FILE,
                    json.toString().getBytes(StandardCharsets.UTF_8));
            put(output, CrashReport.NATIVE_DUMP_FILE, readAll(dump));
            put(output, CrashReport.DEVICE_FILE,
                    CrashReport.deviceText("browser", "").getBytes(StandardCharsets.UTF_8));
            File crashLog = logFileForCrash(timestamp);
            if (crashLog != null) {
                put(output, CrashReport.LOG_TAIL_FILE, readTail(crashLog, MAX_LOG_TAIL));
            }
        } catch (Exception e) {
            VeloLog.w(TAG, "[velo.crash] package native crash failed: " + e);
            tmp.delete();
            return false;
        }
        return tmp.renameTo(target);
    }

    private File logFileForCrash(long crashTimeMs) {
        File[] files = mLogDir.listFiles((dir, name) -> name.endsWith(".log"));
        if (files == null || files.length == 0) {
            return null;
        }
        Arrays.sort(files, Comparator.comparingLong(File::lastModified));
        File best = null;
        for (File file : files) {
            // 崩溃进程的日志通常和 dump 同一时间落盘。新启动的进程日志明显更晚，
            // 不能拿它来充当崩溃现场日志。
            if (file.lastModified() <= crashTimeMs + 2000) {
                best = file;
            }
        }
        if (best != null) {
            return best;
        }
        best = files[0];
        long bestDelta = Math.abs(best.lastModified() - crashTimeMs);
        for (File file : files) {
            long delta = Math.abs(file.lastModified() - crashTimeMs);
            if (delta < bestDelta) {
                best = file;
                bestDelta = delta;
            }
        }
        return best;
    }

    private static byte[] readAll(File file) throws Exception {
        try (FileInputStream input = new FileInputStream(file)) {
            return readAll(input);
        }
    }

    private static byte[] readAll(InputStream input) throws Exception {
        java.io.ByteArrayOutputStream output = new java.io.ByteArrayOutputStream();
        byte[] buffer = new byte[16 * 1024];
        int count;
        while ((count = input.read(buffer)) != -1) {
            output.write(buffer, 0, count);
        }
        return output.toByteArray();
    }

    private static byte[] readTail(File file, long maxBytes) throws Exception {
        long length = file.length();
        long start = Math.max(0, length - maxBytes);
        int size = (int) Math.min(maxBytes, length - start);
        byte[] data = new byte[size];
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            input.seek(start);
            input.readFully(data);
        }
        return data;
    }

    private static void put(ZipOutputStream output, String name, byte[] data)
            throws Exception {
        output.putNextEntry(new ZipEntry(name));
        output.write(data);
        output.closeEntry();
    }
}
