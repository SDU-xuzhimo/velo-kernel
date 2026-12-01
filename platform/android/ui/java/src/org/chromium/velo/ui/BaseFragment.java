// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui;

import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Toast;

import androidx.annotation.LayoutRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;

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

    protected final void toast(CharSequence message) {
        if (isAdded() && getContext() != null) {
            Toast.makeText(getContext(), message, Toast.LENGTH_SHORT).show();
        }
    }
}
