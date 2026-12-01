// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui;

import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import android.widget.Toast;

import androidx.annotation.LayoutRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;

import org.chromium.velo.R;
import org.chromium.velo.VeloApplication;
import org.chromium.velo.VeloRuntime;

/**
 * 所有产品页面 Fragment 的基类。
 *
 * <p>负责三件固定的事：加载布局、跟随生命周期订阅 Runtime 事件、提供 Application/Runtime
 * 访问入口。子类只关心自己的视图和业务状态，不再重复写这些模板代码。
 */
public abstract class BaseFragment extends Fragment implements VeloRuntime.EventListener {
    private VeloApplication mApplication;
    private boolean mRedirectingToLogin;

    @LayoutRes
    protected abstract int getLayoutId();

    /** 视图创建完成后的初始化入口。 */
    protected void initView(@NonNull View root) {}

    @Nullable
    @Override
    public View onCreateView(
            @NonNull LayoutInflater inflater,
            @Nullable ViewGroup container,
            @Nullable Bundle savedInstanceState) {
        return inflater.inflate(getLayoutId(), container, false);
    }

    @Override
    public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState) {
        super.onViewCreated(view, savedInstanceState);
        initView(view);
    }

    @Override
    public void onStart() {
        super.onStart();
        app().addEventListener(this);
    }

    @Override
    public void onStop() {
        app().removeEventListener(this);
        super.onStop();
    }

    @Override
    public final void onEvent(String type, String payload) {
        onAppEvent(type, payload);
    }

    /** 子类按需处理 Runtime 事件；默认忽略。 */
    protected void onAppEvent(String type, String payload) {}

    @NonNull
    protected final VeloApplication app() {
        if (mApplication == null) {
            mApplication = (VeloApplication) requireActivity().getApplication();
        }
        return mApplication;
    }

    @Nullable
    protected final VeloRuntime runtime() {
        return app().getRuntime();
    }

    protected final void runWhenRuntimeReady(@NonNull Runnable action) {
        app().addRuntimeReadyCallback(
                () -> {
                    if (isAdded() && getActivity() != null) {
                        action.run();
                    }
                });
    }

    /** 优先读取 Runtime 的实时状态，未就绪时回退到 Application 缓存的事件。 */
    @NonNull
    protected final String currentAuthState() {
        VeloRuntime runtime = runtime();
        if (runtime != null) {
            String state = runtime.getAuthState();
            if (state != null && !state.isEmpty() && !"uninitialized".equals(state)) {
                return state;
            }
        }
        return stateFromPayload(app().getLastAuthStatePayload());
    }

    @NonNull
    protected static String stateFromPayload(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return "";
        }
        try {
            return new org.json.JSONObject(payload).optString("state", "");
        } catch (org.json.JSONException e) {
            return "";
        }
    }

    /**
     * 处理所有二级页共用的会话失效事件。
     *
     * @return true 表示该事件属于会话生命周期，调用方无需继续处理。
     */
    protected final boolean handleSessionEndEvent(String type, String payload) {
        switch (type) {
            case "signaling.state":
                if (payload != null && payload.contains("\"code\":4001")) {
                    SessionExitState.markKicked();
                    return true;
                }
                return false;
            case "auth.error":
                if (payload != null && payload.contains("\"code\":\"session_invalid\"")) {
                    SessionExitState.markExpired();
                    return true;
                }
                return false;
            case "auth.state":
                if ("logged_out".equals(stateFromPayload(payload))) {
                    if (!mRedirectingToLogin && getView() != null) {
                        mRedirectingToLogin = true;
                        getView().post(this::redirectToLogin);
                    }
                    return true;
                }
                return false;
            default:
                return false;
        }
    }

    private void redirectToLogin() {
        if (!isAdded() || getActivity() == null || getActivity().isFinishing()) {
            return;
        }
        NewPageActivity.startLogin(requireActivity(), SessionExitState.consumeNotice());
    }

    protected final void setupPageHeader(
            @NonNull View root, @NonNull CharSequence title, @Nullable CharSequence subtitle) {
        TextView titleView = root.findViewById(R.id.page_header_title);
        TextView subtitleView = root.findViewById(R.id.page_header_subtitle);
        titleView.setText(title);
        if (subtitle == null || subtitle.length() == 0) {
            subtitleView.setVisibility(View.GONE);
        } else {
            subtitleView.setText(subtitle);
            subtitleView.setVisibility(View.VISIBLE);
        }
        root.findViewById(R.id.page_header_back)
                .setOnClickListener(v -> requireActivity().finish());
    }

    protected final void toast(CharSequence message) {
        if (isAdded() && getContext() != null) {
            Toast.makeText(getContext(), message, Toast.LENGTH_SHORT).show();
        }
    }
}
