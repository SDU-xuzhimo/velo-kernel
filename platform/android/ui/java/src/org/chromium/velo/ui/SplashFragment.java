// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui;

import android.content.Intent;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.View;

import androidx.annotation.NonNull;

import org.chromium.velo.R;

/** 启动闪屏。覆盖 Chromium / Runtime 启动过程，确定登录态后再进入首页或登录页。 */
public class SplashFragment extends BaseFragment {
    private static final long MIN_SHOW_MS = 600;
    private static final long MAX_WAIT_MS = 8000;

    private long mStartMs;
    private boolean mNavigated;

    private final Runnable mEvaluate = this::evaluate;
    private final Runnable mTimeout = this::onTimeout;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_splash;
    }

    @Override
    protected void initView(@NonNull View root) {
        mStartMs = SystemClock.uptimeMillis();
        root.postDelayed(mEvaluate, MIN_SHOW_MS);
        root.postDelayed(mTimeout, MAX_WAIT_MS);
        runWhenRuntimeReady(this::evaluate);
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if ("auth.state".equals(type)) {
            evaluate();
        }
    }

    private void evaluate() {
        if (mNavigated || !isAdded() || getView() == null) {
            return;
        }
        long elapsed = SystemClock.uptimeMillis() - mStartMs;
        if (elapsed < MIN_SHOW_MS) {
            getView().postDelayed(mEvaluate, MIN_SHOW_MS - elapsed);
            return;
        }

        String state = currentAuthState();
        switch (state) {
            case "logged_in":
                goHome();
                break;
            case "password_change_required":
            case "network_unavailable":
            case "logged_out":
                goLogin();
                break;
            case "starting":
            case "restoring":
            case "authenticating":
            case "logging_out":
            case "":
            default:
                // 还没拿到确定状态，继续等；超时由 mTimeout 兜底。
                break;
        }
    }

    private void onTimeout() {
        if (!mNavigated) {
            goLogin();
        }
    }

    private void goHome() {
        if (mNavigated || !isAdded()) {
            return;
        }
        mNavigated = true;
        Intent home = new Intent(requireContext(), HomeActivity.class);
        Intent source = requireActivity().getIntent();
        if (source != null && source.getExtras() != null) {
            Bundle extras = new Bundle(source.getExtras());
            extras.remove(NewPageActivity.EXTRA_FRAGMENT);
            extras.remove(NewPageActivity.EXTRA_FRAGMENT_ARGS);
            home.putExtras(extras);
        }
        startActivity(home);
        requireActivity().finish();
    }

    private void goLogin() {
        if (mNavigated || !isAdded()) {
            return;
        }
        mNavigated = true;
        NewPageActivity.startLogin(
                requireActivity(), /* notice= */ null, requireActivity().getIntent());
    }
}
