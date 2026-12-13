// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.crash;

import android.content.Context;
import android.os.Build;

import org.chromium.base.ContextUtils;
import org.chromium.velo.DeviceInfo;
import org.chromium.velo.VeloVersion;

import org.json.JSONObject;

import java.io.File;

/** Shared crash package constants and device metadata. */
final class CrashReport {
    static final String CRASH_DIR = "crash";
    static final String PENDING_DIR = "pending";
    static final String UPLOADED_DIR = "uploaded";
    static final String METADATA_FILE = "crash.json";
    static final String JAVA_STACK_FILE = "java.txt";
    static final String NATIVE_DUMP_FILE = "native.dmp";
    static final String LOG_TAIL_FILE = "log.txt";
    static final String DEVICE_FILE = "device.txt";

    private CrashReport() {}

    static File crashRoot(File filesDir) {
        return new File(filesDir, CRASH_DIR);
    }

    static File pendingDir(File filesDir) {
        return new File(crashRoot(filesDir), PENDING_DIR);
    }

    static File uploadedDir(File filesDir) {
        return new File(crashRoot(filesDir), UPLOADED_DIR);
    }

    static File crashpadPendingDir(File dataDir) {
        return new File(new File(dataDir, "app_velo/crashpad"), "pending");
    }

    static String deviceName() {
        return Build.MANUFACTURER + " " + Build.MODEL;
    }

    static String deviceText(String process, String username) {
        String packageName = "org.SKZN.velo";
        Context context = ContextUtils.getApplicationContext();
        if (context != null && context.getPackageName() != null) {
            packageName = context.getPackageName();
        }
        return "SKTalk crash report\n"
                + "app_version="
                + VeloVersion.get()
                + "\n"
                + "package="
                + packageName
                + "\n"
                + "device="
                + deviceName()
                + "\n"
                + "android="
                + Build.VERSION.RELEASE
                + " (SDK "
                + Build.VERSION.SDK_INT
                + ")\n"
                + "platform="
                + DeviceInfo.getPlatform()
                + "\n"
                + "process="
                + process
                + "\n"
                + "username="
                + username
                + "\n";
    }

    static JSONObject baseMetadata(long timestampMs, String kind, String process) {
        JSONObject json = new JSONObject();
        try {
            json.put("kind", kind);
            json.put("timestamp_ms", timestampMs);
            json.put("app_version", VeloVersion.get());
            json.put("platform", DeviceInfo.getPlatform());
            json.put("device", deviceName());
            json.put("process", process);
        } catch (Exception ignored) {
        }
        return json;
    }

    static String safeString(JSONObject json, String key) {
        return json == null ? "" : json.optString(key, "");
    }

    static long safeLong(JSONObject json, String key, long fallback) {
        return json == null ? fallback : json.optLong(key, fallback);
    }
}
