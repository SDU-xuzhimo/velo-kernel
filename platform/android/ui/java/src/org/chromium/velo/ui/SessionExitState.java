// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui;

import androidx.annotation.Nullable;

import org.chromium.velo.ui.login.LoginFragment;

/**
 * 跨 Fragment 传递“为什么回到登录页”。
 *
 * <p>登录态失效事件（auth.state=logged_out）与具体原因（WS 4001 / HTTP 401 / 主动退出）是分开
 * 到达的，这里先记录原因，等真正跳转登录页时再消费。
 */
public final class SessionExitState {
    private static final Object LOCK = new Object();

    @Nullable private static String sNotice;
    private static boolean sManualLogout;

    private SessionExitState() {}

    public static void markKicked() {
        synchronized (LOCK) {
            if (!sManualLogout) {
                sNotice = LoginFragment.NOTICE_KICKED;
            }
        }
    }

    public static void markExpired() {
        synchronized (LOCK) {
            if (!sManualLogout && sNotice == null) {
                sNotice = LoginFragment.NOTICE_EXPIRED;
            }
        }
    }

    public static void markManualLogout() {
        synchronized (LOCK) {
            sManualLogout = true;
            sNotice = null;
        }
    }

    /** 返回登录页需要展示的提示；主动退出返回 null。 */
    @Nullable
    public static String consumeNotice() {
        synchronized (LOCK) {
            String notice = sNotice;
            sNotice = null;
            sManualLogout = false;
            return notice;
        }
    }

    public static void clear() {
        synchronized (LOCK) {
            sNotice = null;
            sManualLogout = false;
        }
    }
}
