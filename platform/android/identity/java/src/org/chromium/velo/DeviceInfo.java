// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.provider.Settings;

import java.util.UUID;

/**
 * 设备身份：优先使用 Android ID。
 *
 * <p>Android 8+ 的 ANDROID_ID 按“设备 + 用户 + App 签名”作用域生成，卸载重装通常保持不变；
 * 恢复出厂、更换签名或部分 OEM 异常场景仍可能变化，因此它不是绝对不变的硬件 ID。
 * 读取不到时回退到 App 私有 SharedPreferences 中的随机 UUID。
 *
 * <p>device_id 不是认证凭证，也不随登录态清除；用于会话/设备列表和后续推送关联。
 */
public final class DeviceInfo {
    private static final String PREFS_NAME = "velo_identity";
    private static final String KEY_FALLBACK_DEVICE_ID = "fallback_device_id";
    // 少数旧设备返回的已知无效 Android ID。
    private static final String BAD_ANDROID_ID = "9774d56d682e549c";

    private DeviceInfo() {}

    /** 读取 Android ID；不可用时回退到随机 UUID。 */
    public static String getOrCreateDeviceId(Context context) {
        synchronized (DeviceInfo.class) {
            String androidId =
                    Settings.Secure.getString(
                            context.getContentResolver(), Settings.Secure.ANDROID_ID);
            if (androidId != null) {
                androidId = androidId.trim();
                if (!androidId.isEmpty() && !BAD_ANDROID_ID.equalsIgnoreCase(androidId)) {
                    return androidId;
                }
            }

            SharedPreferences prefs =
                    context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
            String id = prefs.getString(KEY_FALLBACK_DEVICE_ID, null);
            if (id == null || id.isEmpty()) {
                id = UUID.randomUUID().toString();
                prefs.edit().putString(KEY_FALLBACK_DEVICE_ID, id).apply();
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
