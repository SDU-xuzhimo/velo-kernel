// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;

import java.util.UUID;

/**
 * 设备身份：每个 App 安装实例固定不变的 device_id。
 *
 * <p>device_id 不是认证凭证，也不随登录态清除；用于会话/设备列表和后续推送关联。
 */
public final class DeviceInfo {
    private static final String PREFS_NAME = "velo_identity";
    private static final String KEY_DEVICE_ID = "device_id";

    private DeviceInfo() {}

    /** 读取或生成 device_id；首次调用时写入 app 私有 SharedPreferences。 */
    public static String getOrCreateDeviceId(Context context) {
        synchronized (DeviceInfo.class) {
            SharedPreferences prefs =
                    context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
            String id = prefs.getString(KEY_DEVICE_ID, null);
            if (id == null || id.isEmpty()) {
                id = UUID.randomUUID().toString();
                prefs.edit().putString(KEY_DEVICE_ID, id).apply();
            }
            return id;
        }
    }

    /** 展示用设备名，如 "Xiaomi 14"；服务端仅作为展示字段，不能用于认证。 */
    public static String getDeviceName() {
        String manufacturer =
                Build.MANUFACTURER == null ? "" : Build.MANUFACTURER.trim();
        String model = Build.MODEL == null ? "" : Build.MODEL.trim();
        if (manufacturer.isEmpty()) {
            return model;
        }
        if (model.toLowerCase().startsWith(manufacturer.toLowerCase())) {
            return model;
        }
        return manufacturer + " " + model;
    }

    public static String getPlatform() {
        return "android";
    }
}
