// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.os.Process;
import android.util.Log;

import java.io.BufferedWriter;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Java 侧异步文件 sink：有界队列 + 后台线程 + 大小轮转 + 保留期清理。
 *
 * <p>活动文件 java-main.log，轮转后 java-main-&lt;ts&gt;.log。
 */
final class VeloFileSink {
    private static final long MAX_FILE_SIZE = 5L * 1024 * 1024;
    private static final int MAX_ROTATED_FILES = 5;
    private static final long MAX_AGE_MS = 7L * 24 * 60 * 60 * 1000;
    private static final int MAX_PENDING = 10000;

    private final File mDir;
    private final String mPrefix;
    private final ArrayDeque<String> mQueue = new ArrayDeque<>();
    private final Thread mWriter;
    private final AtomicLong mDropped = new AtomicLong();
    private final SimpleDateFormat mDateFormat =
            new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US);

    private final File mActive;
    private BufferedWriter mOut;
    private long mSize;
    private boolean mQuit;

    VeloFileSink(File dir, String prefix) {
        mDir = dir;
        mPrefix = prefix;
        mDir.mkdirs();
        mActive = new File(mDir, prefix + ".log");
        mWriter = new Thread(this::runLoop, "velo-vlog-writer");
        mWriter.setDaemon(true);
        mWriter.start();
    }

    void write(int priority, String module, String msg) {
        final String line = format(priority, module, msg);
        synchronized (mQueue) {
            if (mQueue.size() >= MAX_PENDING) {
                mDropped.incrementAndGet();
                return;
            }
            mQueue.addLast(line);
            mQueue.notifyAll();
        }
    }

    private void runLoop() {
        try {
            openActive();
            while (true) {
                String line;
                synchronized (mQueue) {
                    while (mQueue.isEmpty() && !mQuit) {
                        mQueue.wait(1000);
                    }
                    if (mQueue.isEmpty() && mQuit) {
                        break;
                    }
                    line = mQueue.pollFirst();
                }
                if (line != null) {
                    append(line);
                }
            }
        } catch (InterruptedException ignored) {
            // 进程退出。
        } finally {
            closeActive();
        }
    }

    private void append(String line) {
        try {
            if (mOut == null) {
                openActive();
            }
            final long bytes = line.getBytes(StandardCharsets.UTF_8).length;
            if (mSize > 0 && mSize + bytes > MAX_FILE_SIZE) {
                rotate();
            }
            mOut.write(line);
            mOut.write('\n');
            mOut.flush();
            mSize += bytes + 1;
        } catch (IOException e) {
            // 日志不能拖垮业务。
        }
    }

    private void openActive() {
        try {
            mSize = mActive.length();
            mOut =
                    new BufferedWriter(
                            new OutputStreamWriter(
                                    new FileOutputStream(mActive, true),
                                    StandardCharsets.UTF_8));
            cleanupOldFiles();
        } catch (IOException e) {
            mOut = null;
        }
    }

    private void rotate() {
        closeActive();
        final File rotated =
                new File(
                        mDir,
                        mPrefix
                                + "-"
                                + System.currentTimeMillis()
                                + ".log");
        //noinspection ResultOfMethodCallIgnored
        mActive.renameTo(rotated);
        openActive();
    }

    private void closeActive() {
        if (mOut == null) return;
        try {
            mOut.flush();
            mOut.close();
        } catch (IOException ignored) {
        }
        mOut = null;
    }

    private void cleanupOldFiles() {
        final File[] files =
                mDir.listFiles(
                        f ->
                                f.isFile()
                                        && f.getName().startsWith(mPrefix + "-")
                                        && f.getName().endsWith(".log"));
        if (files == null || files.length == 0) return;

        final long now = System.currentTimeMillis();
        Arrays.sort(files, (a, b) -> Long.compare(a.lastModified(), b.lastModified()));

        final int toDelete = files.length - MAX_ROTATED_FILES;
        for (int i = 0; i < files.length; i++) {
            final boolean tooOld = now - files[i].lastModified() > MAX_AGE_MS;
            final boolean exceedCount = i < toDelete;
            if (tooOld || exceedCount) {
                //noinspection ResultOfMethodCallIgnored
                files[i].delete();
            }
        }
    }

    private String format(int priority, String module, String msg) {
        return String.format(
                Locale.US,
                "[%s][%c][%d,%d][%s] %s",
                mDateFormat.format(new Date()),
                priorityChar(priority),
                Process.myPid(),
                Process.myTid(),
                module,
                msg);
    }

    private static char priorityChar(int priority) {
        switch (priority) {
            case Log.VERBOSE:
                return 'V';
            case Log.DEBUG:
                return 'D';
            case Log.INFO:
                return 'I';
            case Log.WARN:
                return 'W';
            case Log.ERROR:
                return 'E';
            case Log.ASSERT:
                return 'F';
            default:
                return '?';
        }
    }
}
