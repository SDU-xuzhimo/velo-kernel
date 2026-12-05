// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.graphics.Bitmap;

import androidx.annotation.Nullable;

import org.chromium.velo.VeloLog;

import java.util.LinkedHashMap;
import java.util.Map;

/**
 * 进程级头像 Bitmap 缓存，按 avatar_file_id 去重。
 *
 * <p>头像文件本身由下载层缓存；这里避免 Fragment 重建后重复 decode，也避免同一头像
 * 被多条消息引用时反复解码。使用按字节计量的 LRU 控制内存上限。
 */
public final class AvatarCache {
    private static final String TAG = "VeloAvatar";
    private static final int MAX_BYTES = (int) (Runtime.getRuntime().maxMemory() / 8);
    private static final Object LOCK = new Object();

    private static final LinkedHashMap<String, Bitmap> CACHE =
            new LinkedHashMap<String, Bitmap>(16, 0.75f, true);

    private AvatarCache() {}

    @Nullable
    public static Bitmap get(String avatarFileId) {
        if (avatarFileId == null || avatarFileId.isEmpty()) {
            return null;
        }
        synchronized (LOCK) {
            return CACHE.get(avatarFileId);
        }
    }

    public static void put(String avatarFileId, Bitmap bitmap) {
        if (avatarFileId == null || avatarFileId.isEmpty() || bitmap == null
                || bitmap.isRecycled()) {
            return;
        }
        synchronized (LOCK) {
            CACHE.put(avatarFileId, bitmap);
            trimToSize();
        }
    }

    public static void clear() {
        synchronized (LOCK) {
            CACHE.clear();
        }
    }

    private static void trimToSize() {
        long total = sizeBytes();
        if (total <= MAX_BYTES) {
            return;
        }
        VeloLog.i(TAG, "[velo.ui] trim avatar cache bytes=" + total);
        // LinkedHashMap 的迭代顺序是访问顺序，最旧的在前。
        while (total > MAX_BYTES && !CACHE.isEmpty()) {
            Map.Entry<String, Bitmap> eldest =
                    CACHE.entrySet().iterator().next();
            total -= bitmapBytes(eldest.getValue());
            CACHE.remove(eldest.getKey());
        }
    }

    private static long sizeBytes() {
        long total = 0;
        for (Bitmap bitmap : CACHE.values()) {
            total += bitmapBytes(bitmap);
        }
        return total;
    }

    private static int bitmapBytes(@Nullable Bitmap bitmap) {
        return bitmap == null ? 0 : bitmap.getByteCount();
    }
}
