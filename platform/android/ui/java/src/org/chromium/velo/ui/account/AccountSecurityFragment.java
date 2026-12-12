// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.account;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.text.InputType;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.EditText;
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
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.NewPageActivity;
import org.chromium.velo.ui.SessionExitState;

import org.json.JSONException;
import org.json.JSONObject;

import java.util.Locale;

/** 账号与安全页：修改密码、管理登录设备和退出登录。 */
public class AccountSecurityFragment extends BaseFragment {
    private static final String TAG = "Velo";

    private TextView mAvatar;
    private TextView mName;
    private TextView mHandle;
    private TextView mAccount;
    private LinearLayout mActions;

    private String mAvatarFileId = "";
    private String mLoadedAvatarFileId = "";
    private boolean mRedirecting;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_account_security;
    }

    @Override
    protected void initView(@NonNull View root) {
        setupPageHeader(root, "账号与安全", "保护你的账号和登录状态");
        mAvatar = root.findViewById(R.id.security_avatar);
        mName = root.findViewById(R.id.security_name);
        mHandle = root.findViewById(R.id.security_handle);
        mAccount = root.findViewById(R.id.security_account);
        mActions = root.findViewById(R.id.security_actions);

        addAction(
                R.drawable.ic_lock,
                "修改密码",
                "定期更换密码可以提高账号安全性",
                /* danger= */ false,
                v -> showChangePasswordDialog());
        addDivider();
        addAction(
                R.drawable.ic_devices,
                "登录设备",
                "查看和管理当前账号的活跃设备",
                /* danger= */ false,
                v -> NewPageActivity.start(requireActivity(), DeviceListFragment.class));
        addDivider();
        addAction(
                R.drawable.ic_logout,
                "在所有设备退出登录",
                "所有设备都将需要重新验证账号",
                /* danger= */ true,
                v -> confirmLogoutAll());
        addDivider();
        addAction(
                R.drawable.ic_logout,
                "退出当前账号",
                "只退出这台设备",
                /* danger= */ false,
                v -> confirmLogout());

        applyUser(app().getLastAuthUserJson());
    }

    @Override
    public void onStart() {
        super.onStart();
        applyUser(app().getLastAuthUserJson());
        if ("logged_out".equals(currentAuthState())) {
            scheduleRedirectToLogin();
        }
    }

    private void addAction(
            int iconRes,
            String title,
            String subtitle,
            boolean danger,
            View.OnClickListener listener) {
        View row =
                LayoutInflater.from(requireContext())
                        .inflate(R.layout.item_security_action, mActions, false);
        ImageView icon = row.findViewById(R.id.security_action_icon);
        TextView titleView = row.findViewById(R.id.security_action_title);
        TextView subtitleView = row.findViewById(R.id.security_action_subtitle);
        ImageView chevron = row.findViewById(R.id.security_action_chevron);

        icon.setImageResource(iconRes);
        titleView.setText(title);
        subtitleView.setText(subtitle);
        if (danger) {
            icon.setImageTintList(
                    android.content.res.ColorStateList.valueOf(
                            requireContext().getColor(R.color.sk_danger)));
            titleView.setTextColor(requireContext().getColor(R.color.sk_danger));
            subtitleView.setTextColor(requireContext().getColor(R.color.sk_muted));
            View iconBox = (View) icon.getParent();
            iconBox.setBackgroundResource(R.drawable.bg_danger_icon);
            chevron.setImageTintList(
                    android.content.res.ColorStateList.valueOf(
                            requireContext().getColor(R.color.sk_danger)));
        }
        row.setOnClickListener(listener);
        mActions.addView(row);
    }

    private void addDivider() {
        View divider = new View(requireContext());
        divider.setBackgroundColor(requireContext().getColor(R.color.sk_line));
        LinearLayout.LayoutParams params =
                new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT,
                        (int) (getResources().getDisplayMetrics().density + 0.5f));
        params.leftMargin = dp(62);
        divider.setLayoutParams(params);
        mActions.addView(divider);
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
            mAccount.setText(username.isEmpty() ? "" : "当前账号：@" + username);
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

    private void showChangePasswordDialog() {
        Context context = requireContext();
        LinearLayout form = new LinearLayout(context);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText oldInput = passwordInput(context, "当前密码");
        EditText newInput = passwordInput(context, "新密码（至少 8 位）");
        EditText confirmInput = passwordInput(context, "再次输入新密码");
        form.addView(oldInput);
        form.addView(newInput);
        form.addView(confirmInput);

        new AlertDialog.Builder(context)
                .setTitle("修改密码")
                .setView(form)
                .setPositiveButton(
                        "确认",
                        (dialog, which) -> {
                            String oldPassword = oldInput.getText().toString();
                            String newPassword = newInput.getText().toString();
                            String confirmPassword = confirmInput.getText().toString();
                            if (oldPassword.isEmpty() || newPassword.length() < 8) {
                                toast("请输入当前密码，新密码至少 8 位");
                                return;
                            }
                            if (!newPassword.equals(confirmPassword)) {
                                toast("两次输入的新密码不一致");
                                return;
                            }
                            VeloRuntime runtime = runtime();
                            if (runtime == null) {
                                toast("正在启动，请稍候");
                                return;
                            }
                            runtime.changePassword(oldPassword, newPassword);
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void confirmLogoutAll() {
        new AlertDialog.Builder(requireContext())
                .setMessage("在所有设备退出登录？所有设备都将需要重新验证账号。")
                .setPositiveButton(
                        "全部退出",
                        (dialog, which) -> {
                            SessionExitState.markManualLogout();
                            VeloRuntime runtime = runtime();
                            if (runtime == null) {
                                toast("正在启动，请稍候");
                                return;
                            }
                            runtime.logoutAll();
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void confirmLogout() {
        new AlertDialog.Builder(requireContext())
                .setMessage("退出当前账号？")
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

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
            case "auth.user":
                applyUser(payload);
                break;
            case "download.completed":
                handleAvatarDownload(payload);
                break;
            case "auth.password.changed":
                toast("密码已修改");
                break;
            case "auth.password.error":
                toast(passwordErrorMessage(payload));
                break;
            case "signaling.state":
                handleSignalingState(payload);
                break;
            case "auth.error":
                if ("session_invalid".equals(errorCode(payload))) {
                    SessionExitState.markExpired();
                }
                break;
            case "auth.state":
                if ("logged_out".equals(stateFromPayload(payload))) {
                    scheduleRedirectToLogin();
                }
                break;
            default:
                break;
        }
    }

    private void handleSignalingState(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            if (new JSONObject(payload).optInt("code", 0) == 4001) {
                SessionExitState.markKicked();
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad signaling.state payload");
        }
    }

    private void scheduleRedirectToLogin() {
        if (mRedirecting || getView() == null) {
            return;
        }
        mRedirecting = true;
        getView().post(this::redirectToLogin);
    }

    private void redirectToLogin() {
        if (!isAdded() || getActivity() == null || getActivity().isFinishing()) {
            return;
        }
        String notice = SessionExitState.consumeNotice();
        NewPageActivity.startLogin(requireActivity(), notice);
    }

    private String passwordErrorMessage(@Nullable String payload) {
        String code = errorCode(payload);
        if ("invalid_old_password".equals(code)) {
            return "当前密码错误";
        }
        if ("rate_limited".equals(code)) {
            return "尝试过于频繁，请稍后再试";
        }
        if ("network_error".equals(code)) {
            return "网络请求失败，请检查网络";
        }
        return "密码修改失败，请重试";
    }

    private static String errorCode(@Nullable String payload) {
        if (payload == null) {
            return "";
        }
        try {
            return new JSONObject(payload).optString("code", "");
        } catch (JSONException e) {
            return "";
        }
    }

    private static String initialOf(String name) {
        if (name == null || name.trim().isEmpty()) {
            return "U";
        }
        return name.trim().substring(0, 1).toUpperCase(Locale.ROOT);
    }

    private static EditText passwordInput(Context context, String hint) {
        EditText input = new EditText(context);
        input.setHint(hint);
        input.setSingleLine(true);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        return input;
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }
}
