// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.text.style.ReplacementSpan;

/** 输入框里的内置表情 token 占位：显示表情字符，发送时还原为 [emoji:pack:id]。 */
final class EmojiSpan extends ReplacementSpan {
    private final String mToken;
    private final String mText;

    EmojiSpan(String token, String text) {
        mToken = token;
        mText = text;
    }

    String token() {
        return mToken;
    }

    @Override
    public int getSize(
            Paint paint, CharSequence text, int start, int end, Paint.FontMetricsInt fm) {
        return (int) Math.ceil(paint.measureText(mText)) + 1;
    }

    @Override
    public void draw(
            Canvas canvas,
            CharSequence text,
            int start,
            int end,
            float x,
            int top,
            int y,
            int bottom,
            Paint paint) {
        canvas.drawText(mText, x, y, paint);
    }
}
