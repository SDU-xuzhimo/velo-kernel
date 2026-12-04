// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.app.AlertDialog;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.graphics.drawable.RoundedBitmapDrawable;
import androidx.core.graphics.drawable.RoundedBitmapDrawableFactory;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.VeloVersion;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.NewPageActivity;
import org.chromium.velo.ui.SessionExitState;
import org.chromium.velo.ui.account.AccountSecurityFragment;
import org.chromium.velo.ui.account.DeviceListFragment;
import org.chromium.velo.ui.about.AboutFragment;
import org.chromium.velo.ui.account.StorageFragment;
import org.chromium.velo.ui.profile.ProfileEditFragment;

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

    private String mAvatarFileId = "";
    private String mLoadedAvatarFileId = "";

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
        TextView version = root.findViewById(R.id.profile_version);
        version.setText(getString(R.string.profile_version, VeloVersion.get()));

        root.findViewById(R.id.profile_header)
                .setOnClickListener(
                        v ->
                                NewPageActivity.start(
                                        requireActivity(), ProfileEditFragment.class));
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
        addMenu(
                R.drawable.ic_info,
                "关于 SKTalk",
                v -> NewPageActivity.start(requireActivity(), AboutFragment.class));

        applyUser(app().getLastAuthUserJson());
    }

    @Override
    public void onStart() {
        super.onStart();
        applyUser(app().getLastAuthUserJson());
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
            case "auth.user":
                applyUser(payload);
                break;
            case "download.completed":
                handleAvatarDownload(payload);
                break;
            default:
                break;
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
            String avatarFileId = user.optString("avatar_file_id", "");
            boolean avatarChanged = !avatarFileId.equals(mAvatarFileId);
            mAvatarFileId = avatarFileId;
            mName.setText(displayName);
            mHandle.setText(username.isEmpty() ? "" : "@" + username);
            mGameHint.setText("绑定 Steam，展示最近游玩和成就");
            if (avatarFileId.isEmpty()) {
                showInitialAvatar(displayName);
            } else if (avatarChanged) {
                loadAvatar(avatarFileId);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad auth.user payload");
        }
    }

    private void loadAvatar(String fileId) {
        if (fileId.isEmpty() || fileId.equals(mLoadedAvatarFileId)) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            runWhenRuntimeReady(() -> loadAvatar(fileId));
            return;
        }
        mLoadedAvatarFileId = fileId;
        runtime.startCachedDownload(fileId, "avatar");
    }

    private void handleAvatarDownload(@Nullable String payload) {
        if (payload == null || !isAdded() || getContext() == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            JSONObject file = root.optJSONObject("file");
            if (file == null || !"avatar".equals(file.optString("variant", ""))) {
                return;
            }
            if (!mAvatarFileId.equals(file.optString("id", ""))) {
                return;
            }
            String path = file.optString("local_path", "");
            if (path.isEmpty()) {
                return;
            }
            Bitmap bitmap = BitmapFactory.decodeFile(path);
            if (bitmap == null) {
                return;
            }
            RoundedBitmapDrawable drawable =
                    RoundedBitmapDrawableFactory.create(getResources(), bitmap);
            drawable.setCircular(true);
            mAvatar.setText("");
            mAvatar.setBackground(drawable);
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad download.completed payload");
        }
    }

    private void showInitialAvatar(String displayName) {
        mAvatar.setBackgroundResource(R.drawable.bg_avatar);
        mAvatar.setText(initialOf(displayName));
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

}
