// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.content.Context;
import android.graphics.Typeface;
import android.text.TextUtils;
import android.util.AttributeSet;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.GridLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import androidx.annotation.Nullable;

import org.chromium.velo.R;
import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** 频道底部表情面板：小黄豆 / 收藏 两个 tab。 */
public class EmojiPanelView extends LinearLayout {
    public static final class EmojiItem {
        String packId = "";
        String itemId = "";
        String name = "";
        String text = "";
    }

    public static final class Sticker {
        String fileId = "";
        String name = "";
        String mime = "";
        long sizeBytes;
    }

    public interface Listener {
        void onEmojiSelected(EmojiItem item);

        void onStickerSelected(Sticker sticker);

        void onStickerLongPressed(Sticker sticker);

        void loadStickerImage(ImageView view, Sticker sticker);
    }

    private final List<EmojiItem> mEmojis = new ArrayList<>();
    private final List<Sticker> mStickers = new ArrayList<>();
    private final TextView mYellowTab;
    private final TextView mFavoriteTab;
    private final ScrollView mContentScroll;
    private final GridLayout mContentGrid;
    @Nullable private Listener mListener;
    private int mSelectedTab;

    public EmojiPanelView(Context context) {
        this(context, null);
    }

    public EmojiPanelView(Context context, @Nullable AttributeSet attrs) {
        super(context, attrs);
        setOrientation(VERTICAL);
        setBackgroundColor(context.getColor(R.color.sk_surface));

        LinearLayout tabs = new LinearLayout(context);
        tabs.setOrientation(HORIZONTAL);
        tabs.setGravity(Gravity.CENTER_VERTICAL);
        tabs.setPadding(dp(16), dp(4), dp(16), dp(4));
        addView(
                tabs,
                new LinearLayout.LayoutParams(
                        LayoutParams.MATCH_PARENT, dp(44)));

        mYellowTab = buildTab(context, "小黄豆");
        mYellowTab.setOnClickListener(v -> selectTab(0));
        tabs.addView(mYellowTab);

        mFavoriteTab = buildTab(context, "收藏");
        mFavoriteTab.setOnClickListener(v -> selectTab(1));
        tabs.addView(mFavoriteTab);

        View divider = new View(context);
        divider.setBackgroundColor(context.getColor(R.color.sk_line));
        addView(divider, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, dp(1)));

        mContentScroll = new ScrollView(context);
        mContentScroll.setFillViewport(true);
        mContentScroll.setClipToPadding(false);
        mContentScroll.setPadding(dp(10), dp(8), dp(10), dp(12));
        addView(
                mContentScroll,
                new LinearLayout.LayoutParams(
                        LayoutParams.MATCH_PARENT, 0, 1f));

        mContentGrid = new GridLayout(context);
        mContentGrid.setColumnCount(8);
        mContentScroll.addView(
                mContentGrid,
                new FrameLayout.LayoutParams(
                        LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        selectTab(0);
    }

    public void setListener(Listener listener) {
        mListener = listener;
    }

    public void setCatalogJson(@Nullable String json) {
        mEmojis.clear();
        if (!TextUtils.isEmpty(json)) {
            try {
                JSONObject root = new JSONObject(json);
                JSONArray packs = root.optJSONArray("packs");
                if (packs != null) {
                    for (int p = 0; p < packs.length(); p++) {
                        JSONObject pack = packs.optJSONObject(p);
                        if (pack == null) {
                            continue;
                        }
                        String packId = pack.optString("id", "");
                        JSONArray items = pack.optJSONArray("items");
                        if (items == null) {
                            continue;
                        }
                        for (int i = 0; i < items.length(); i++) {
                            JSONObject source = items.optJSONObject(i);
                            if (source == null) {
                                continue;
                            }
                            EmojiItem item = new EmojiItem();
                            item.packId = packId;
                            item.itemId = source.optString("id", "");
                            item.name = source.optString("name", "");
                            item.text = source.optString("text", "");
                            if (!TextUtils.isEmpty(item.text)) {
                                mEmojis.add(item);
                            }
                        }
                    }
                }
            } catch (Exception ignored) {
                // Keep an empty panel on malformed catalog data.
            }
        }
        if (mSelectedTab == 0) {
            rebuildContent();
        }
    }

    public void setStickers(@Nullable List<Sticker> stickers) {
        mStickers.clear();
        if (stickers != null) {
            mStickers.addAll(stickers);
        }
        if (mSelectedTab == 1) {
            rebuildContent();
        }
    }

    public void selectTab(int tab) {
        mSelectedTab = tab == 1 ? 1 : 0;
        boolean yellow = mSelectedTab == 0;
        mYellowTab.setTextColor(
                getContext().getColor(yellow ? R.color.sk_primary : R.color.sk_muted));
        mFavoriteTab.setTextColor(
                getContext().getColor(yellow ? R.color.sk_muted : R.color.sk_primary));
        mYellowTab.setTypeface(null, yellow ? Typeface.BOLD : 0);
        mFavoriteTab.setTypeface(null, yellow ? 0 : Typeface.BOLD);
        rebuildContent();
    }

    private void rebuildContent() {
        mContentGrid.removeAllViews();
        if (mSelectedTab == 0) {
            mContentGrid.setColumnCount(8);
            for (EmojiItem item : mEmojis) {
                TextView cell = new TextView(getContext());
                cell.setText(item.text);
                cell.setTextSize(24);
                cell.setGravity(Gravity.CENTER);
                cell.setPadding(dp(2), dp(2), dp(2), dp(2));
                cell.setOnClickListener(
                        v -> {
                            if (mListener != null) {
                                mListener.onEmojiSelected(item);
                            }
                        });
                GridLayout.LayoutParams params = new GridLayout.LayoutParams();
                params.width = 0;
                params.height = dp(44);
                params.columnSpec = GridLayout.spec(GridLayout.UNDEFINED, 1f);
                params.setMargins(dp(1), dp(1), dp(1), dp(1));
                mContentGrid.addView(cell, params);
            }
            return;
        }

        mContentGrid.setColumnCount(5);
        if (mStickers.isEmpty()) {
            TextView hint = new TextView(getContext());
            hint.setText("在频道图片上长按，即可收藏为表情");
            hint.setTextColor(getContext().getColor(R.color.sk_muted));
            hint.setTextSize(11);
            hint.setPadding(dp(6), dp(12), dp(6), dp(12));
            GridLayout.LayoutParams params = new GridLayout.LayoutParams();
            params.columnSpec = GridLayout.spec(0, 5);
            mContentGrid.addView(hint, params);
            return;
        }
        for (Sticker sticker : mStickers) {
            ImageView image = new ImageView(getContext());
            int size = dp(58);
            GridLayout.LayoutParams params = new GridLayout.LayoutParams();
            params.width = size;
            params.height = size;
            params.setMargins(dp(3), dp(3), dp(3), dp(3));
            image.setLayoutParams(params);
            image.setScaleType(ImageView.ScaleType.CENTER_CROP);
            image.setBackgroundResource(R.drawable.bg_image_placeholder);
            if (mListener != null) {
                mListener.loadStickerImage(image, sticker);
            }
            image.setOnClickListener(
                    v -> {
                        if (mListener != null) {
                            mListener.onStickerSelected(sticker);
                        }
                    });
            image.setOnLongClickListener(
                    v -> {
                        if (mListener != null) {
                            mListener.onStickerLongPressed(sticker);
                        }
                        return true;
                    });
            mContentGrid.addView(image, params);
        }
    }

    private static TextView buildTab(Context context, String label) {
        TextView tab = new TextView(context);
        tab.setText(label);
        tab.setTextSize(13);
        tab.setGravity(Gravity.CENTER);
        int padH = (int) (context.getResources().getDisplayMetrics().density * 14 + 0.5f);
        int padV = (int) (context.getResources().getDisplayMetrics().density * 6 + 0.5f);
        tab.setPadding(padH, padV, padH, padV);
        LinearLayout.LayoutParams params =
                new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.MATCH_PARENT);
        params.rightMargin = (int) (context.getResources().getDisplayMetrics().density * 16 + 0.5f);
        tab.setLayoutParams(params);
        return tab;
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }
}
