// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.graphics.Bitmap;

import androidx.annotation.Nullable;

import org.chromium.velo.VeloLog;

import java.util.LinkedHashMap;
import java.util.Map;

/** 频道图片缩略图的进程级 Bitmap 缓存，按 file_id/variant 去重。 */
public final class ThumbnailCache {
    private static final String TAG = "VeloThumb";
    private static final int MAX_BYTES = (int) (Runtime.getRuntime().maxMemory() / 8);
    private static final Object LOCK = new Object();

    private static final LinkedHashMap<String, Bitmap> CACHE =
            new LinkedHashMap<String, Bitmap>(16, 0.75f, true);

    private ThumbnailCache() {}

    @Nullable
    public static Bitmap get(String key) {
        if (key == null || key.isEmpty()) {
            return null;
        }
        synchronized (LOCK) {
            return CACHE.get(key);
        }
    }

    public static void put(String key, Bitmap bitmap) {
        if (key == null || key.isEmpty() || bitmap == null || bitmap.isRecycled()) {
            return;
        }
        synchronized (LOCK) {
            CACHE.put(key, bitmap);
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
        VeloLog.i(TAG, "[velo.ui] trim thumbnail cache bytes=" + total);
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
