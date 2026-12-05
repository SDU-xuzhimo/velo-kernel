// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.content.Context;
import android.content.SharedPreferences;
import android.text.TextUtils;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** 本机收藏的表情。只存 file_id 和展示所需元数据，不复制图片。 */
final class StickerStore {
    private static final String PREFS = "velo_stickers";
    private static final String KEY_FAVORITES = "favorites";
    private static final int MAX_FAVORITES = 60;

    private StickerStore() {}

    static final class Sticker {
        String fileId = "";
        String name = "";
        String mime = "";
        long sizeBytes;
    }

    static List<Sticker> load(Context context) {
        List<Sticker> result = new ArrayList<>();
        SharedPreferences prefs =
                context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        String raw = prefs.getString(KEY_FAVORITES, "[]");
        try {
            JSONArray array = new JSONArray(raw);
            for (int i = 0; i < array.length(); i++) {
                JSONObject item = array.optJSONObject(i);
                if (item == null) {
                    continue;
                }
                Sticker sticker = new Sticker();
                sticker.fileId = item.optString("file_id", "");
                sticker.name = item.optString("name", "");
                sticker.mime = item.optString("mime", "");
                sticker.sizeBytes = (long) item.optDouble("size", 0);
                if (!TextUtils.isEmpty(sticker.fileId)) {
                    result.add(sticker);
                }
            }
        } catch (JSONException ignored) {
            // Corrupt local state; treat as empty.
        }
        return result;
    }

    static boolean contains(Context context, String fileId) {
        if (TextUtils.isEmpty(fileId)) {
            return false;
        }
        for (Sticker sticker : load(context)) {
            if (fileId.equals(sticker.fileId)) {
                return true;
            }
        }
        return false;
    }

    static void add(Context context, Sticker sticker) {
        if (sticker == null || TextUtils.isEmpty(sticker.fileId)) {
            return;
        }
        List<Sticker> stickers = load(context);
        for (Sticker existing : stickers) {
            if (sticker.fileId.equals(existing.fileId)) {
                return;
            }
        }
        stickers.add(0, sticker);
        while (stickers.size() > MAX_FAVORITES) {
            stickers.remove(stickers.size() - 1);
        }
        save(context, stickers);
    }

    static void remove(Context context, String fileId) {
        if (TextUtils.isEmpty(fileId)) {
            return;
        }
        List<Sticker> stickers = load(context);
        for (int i = stickers.size() - 1; i >= 0; i--) {
            if (fileId.equals(stickers.get(i).fileId)) {
                stickers.remove(i);
            }
        }
        save(context, stickers);
    }

    private static void save(Context context, List<Sticker> stickers) {
        JSONArray array = new JSONArray();
        for (Sticker sticker : stickers) {
            JSONObject item = new JSONObject();
            try {
                item.put("file_id", sticker.fileId);
                item.put("name", sticker.name == null ? "" : sticker.name);
                item.put("mime", sticker.mime == null ? "" : sticker.mime);
                item.put("size", (double) sticker.sizeBytes);
                array.put(item);
            } catch (JSONException ignored) {
                // JSONObject never throws for these primitive writes.
            }
        }
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .edit()
                .putString(KEY_FAVORITES, array.toString())
                .apply();
    }
}
