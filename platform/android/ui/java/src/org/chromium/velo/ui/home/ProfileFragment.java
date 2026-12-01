// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.app.AlertDialog;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.NewPageActivity;
import org.chromium.velo.ui.SessionExitState;
import org.chromium.velo.ui.account.AccountSecurityFragment;
import org.chromium.velo.ui.account.DeviceListFragment;
import org.chromium.velo.ui.account.StorageFragment;

import org.json.JSONException;
import org.json.JSONObject;

import java.util.Locale;

/** 我的页面。数据来自 auth.user，菜单进入对应二级页。 */
public class ProfileFragment extends BaseFragment {
    private static final String TAG = "Velo";

    private TextView mAvatar;
    private TextView mName;
    private TextView mHandle;
    private TextView mGameHint;
    private LinearLayout mMenuContainer;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_profile;
    }

    @Override
    protected void initView(@NonNull View root) {
        mAvatar = root.findViewById(R.id.profile_avatar);
        mName = root.findViewById(R.id.profile_name);
        mHandle = root.findViewById(R.id.profile_handle);
        mGameHint = root.findViewById(R.id.profile_game_hint);
        mMenuContainer = root.findViewById(R.id.profile_menu_container);

        root.findViewById(R.id.profile_header)
                .setOnClickListener(v -> toast("资料编辑即将上线"));
        root.findViewById(R.id.profile_bind_steam)
                .setOnClickListener(v -> toast("Steam 绑定即将上线"));
        root.findViewById(R.id.profile_logout).setOnClickListener(v -> confirmLogout());

        addMenu(R.drawable.ic_volume, "语音设置", v -> toast("语音设置即将上线"));
        addMenu(
                R.drawable.ic_storage,
                "存储空间",
                v -> NewPageActivity.start(requireActivity(), StorageFragment.class));
        addMenu(
                R.drawable.ic_devices,
                "登录设备",
                v -> NewPageActivity.start(requireActivity(), DeviceListFragment.class));
        addMenu(
                R.drawable.ic_shield,
                "账号与安全",
                v -> NewPageActivity.start(requireActivity(), AccountSecurityFragment.class));
        addMenu(R.drawable.ic_bell, "通知与隐私", v -> toast("通知与隐私即将上线"));
        addMenu(R.drawable.ic_info, "关于 SKTalk", v -> showAboutDialog());

        applyUser(app().getLastAuthUserJson());
    }

    @Override
    public void onStart() {
        super.onStart();
        applyUser(app().getLastAuthUserJson());
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if ("auth.user".equals(type)) {
            applyUser(payload);
        }
    }

    private void addMenu(int iconRes, String title, View.OnClickListener listener) {
        View row =
                LayoutInflater.from(requireContext())
                        .inflate(R.layout.item_profile_menu, mMenuContainer, false);
        ImageView icon = row.findViewById(R.id.profile_menu_icon);
        TextView label = row.findViewById(R.id.profile_menu_title);
        icon.setImageResource(iconRes);
        label.setText(title);
        row.setOnClickListener(listener);
        mMenuContainer.addView(row);
    }

    private void applyUser(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject user = new JSONObject(payload);
            String username = user.optString("username", "");
            String displayName = user.optString("display_name", "");
            if (displayName.isEmpty()) {
                displayName = username;
            }
            if (displayName.isEmpty()) {
                displayName = "未登录";
            }
            mName.setText(displayName);
            mHandle.setText(username.isEmpty() ? "" : "@" + username);
            mAvatar.setText(initialOf(displayName));
            mGameHint.setText("绑定 Steam，展示最近游玩和成就");
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad auth.user payload");
        }
    }

    private static String initialOf(String name) {
        if (name == null || name.trim().isEmpty()) {
            return "K";
        }
        return name.trim().substring(0, 1).toUpperCase(Locale.ROOT);
    }

    private void confirmLogout() {
        new AlertDialog.Builder(requireContext())
                .setMessage("确定退出登录？")
                .setPositiveButton(
                        "退出",
                        (dialog, which) -> {
                            SessionExitState.markManualLogout();
                            VeloRuntime runtime = runtime();
                            if (runtime == null) {
                                toast("正在启动，请稍候");
                                return;
                            }
                            runtime.logout();
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void showAboutDialog() {
        new AlertDialog.Builder(requireContext())
                .setTitle("关于 SKTalk")
                .setMessage("SKTalk v1.0.0\n\n频道 · 文字 · 语音 · 游戏库")
                .setPositiveButton("知道了", null)
                .show();
    }
}
