// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.app.AlertDialog;
import android.content.Context;
import android.text.InputType;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.SessionExitState;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.Locale;

/** 我的页面。数据来自 auth.user，菜单操作直接调用 Runtime。 */
public class ProfileFragment extends BaseFragment {
    private static final String TAG = "Velo";

    private TextView mAvatar;
    private TextView mName;
    private TextView mHandle;
    private TextView mGameHint;
    private LinearLayout mMenuContainer;
    private LinearLayout mSessionsContainer;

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
        addMenu(R.drawable.ic_storage, "存储空间", v -> toast("存储空间即将上线"));
        addMenu(R.drawable.ic_devices, "登录设备", v -> showSessionsDialog());
        addMenu(R.drawable.ic_shield, "账号与安全", v -> showAccountSecurityDialog());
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
        switch (type) {
            case "auth.user":
                applyUser(payload);
                break;
            case "auth.sessions":
                renderSessions(payload);
                break;
            case "auth.sessions.error":
                toast("设备列表加载失败");
                break;
            case "auth.password.changed":
                toast("密码已修改");
                break;
            case "auth.password.error":
                toast("密码修改失败，请检查当前密码");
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

    private void showAccountSecurityDialog() {
        new AlertDialog.Builder(requireContext())
                .setTitle("账号与安全")
                .setItems(
                        new String[] {"修改密码", "在所有设备退出登录"},
                        (dialog, which) -> {
                            if (which == 0) {
                                showChangePasswordDialog();
                            } else {
                                confirmLogoutAll();
                            }
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private void showChangePasswordDialog() {
        Context context = requireContext();
        LinearLayout form = new LinearLayout(context);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText oldInput = passwordInput(context, "当前密码");
        EditText newInput = passwordInput(context, "新密码（至少 8 位）");
        form.addView(oldInput);
        form.addView(newInput);

        new AlertDialog.Builder(context)
                .setTitle("修改密码")
                .setView(form)
                .setPositiveButton(
                        "确认",
                        (dialog, which) -> {
                            String oldPassword = oldInput.getText().toString();
                            String newPassword = newInput.getText().toString();
                            if (oldPassword.isEmpty() || newPassword.length() < 8) {
                                toast("请输入当前密码，新密码至少 8 位");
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
                .setMessage("在所有设备退出登录？其他设备会立即下线。")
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

    private void showSessionsDialog() {
        Context context = requireContext();
        mSessionsContainer = new LinearLayout(context);
        mSessionsContainer.setOrientation(LinearLayout.VERTICAL);
        mSessionsContainer.setPadding(dp(20), dp(8), dp(20), dp(8));

        TextView loading = new TextView(context);
        loading.setText("正在加载设备…");
        loading.setTextColor(requireContext().getColor(R.color.sk_muted));
        loading.setTextSize(12);
        mSessionsContainer.addView(loading);

        AlertDialog dialog =
                new AlertDialog.Builder(context)
                        .setTitle("登录设备")
                        .setView(mSessionsContainer)
                        .setNegativeButton("关闭", null)
                        .create();
        dialog.setOnDismissListener(ignored -> mSessionsContainer = null);
        dialog.show();

        VeloRuntime runtime = runtime();
        if (runtime == null) {
            toast("正在启动，请稍候");
            return;
        }
        runtime.loadSessions();
    }

    private void renderSessions(@Nullable String payload) {
        if (mSessionsContainer == null) {
            return;
        }
        mSessionsContainer.removeAllViews();
        try {
            JSONArray sessions = new JSONObject(payload).optJSONArray("sessions");
            if (sessions == null || sessions.length() == 0) {
                mSessionsContainer.addView(sessionMessage("暂无活跃设备"));
                return;
            }
            for (int i = 0; i < sessions.length(); i++) {
                JSONObject session = sessions.optJSONObject(i);
                if (session != null) {
                    addSessionRow(session);
                }
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad auth.sessions payload");
            mSessionsContainer.addView(sessionMessage("设备列表解析失败"));
        }
    }

    private void addSessionRow(JSONObject session) {
        String id = session.optString("id", "");
        String name = session.optString("device_name", "");
        if (name.isEmpty()) {
            name = session.optString("device_id", "未知设备");
        }
        String platform = session.optString("platform", "");
        boolean current = session.optBoolean("current", false);

        LinearLayout row = new LinearLayout(requireContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(8), 0, dp(8));

        TextView label = new TextView(requireContext());
        String text = name + (platform.isEmpty() ? "" : " · " + platform);
        if (current) {
            text += "（当前设备）";
        }
        label.setText(text);
        label.setTextColor(requireContext().getColor(R.color.sk_ink));
        label.setTextSize(13);
        row.addView(
                label,
                new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, /* weight= */ 1f));

        if (!current) {
            TextView revoke = new TextView(requireContext());
            revoke.setText("下线");
            revoke.setTextColor(requireContext().getColor(R.color.sk_danger));
            revoke.setTextSize(12);
            revoke.setPadding(dp(12), dp(4), 0, dp(4));
            revoke.setOnClickListener(
                    v -> {
                        VeloRuntime runtime = runtime();
                        if (runtime != null && !TextUtils.isEmpty(id)) {
                            runtime.revokeSession(id);
                        }
                    });
            row.addView(revoke);
        }
        mSessionsContainer.addView(row);
    }

    private TextView sessionMessage(String text) {
        TextView view = new TextView(requireContext());
        view.setText(text);
        view.setTextColor(requireContext().getColor(R.color.sk_muted));
        view.setTextSize(12);
        view.setPadding(0, dp(12), 0, dp(12));
        return view;
    }

    private void showAboutDialog() {
        new AlertDialog.Builder(requireContext())
                .setTitle("关于 SKTalk")
                .setMessage("SKTalk v1.0.0\n\n频道 · 文字 · 语音 · 游戏库")
                .setPositiveButton("知道了", null)
                .show();
    }

    private EditText passwordInput(Context context, String hint) {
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
