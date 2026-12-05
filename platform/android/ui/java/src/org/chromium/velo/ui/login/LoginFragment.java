// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.login;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.content.Intent;
import android.text.InputType;
import android.text.TextUtils;
import android.view.View;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import org.chromium.velo.DeviceInfo;
import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.HomeActivity;
import org.chromium.velo.ui.SessionExitState;

import org.json.JSONException;
import org.json.JSONObject;

/** 登录页。负责表单、会话失效提示和登录后的跳转。 */
public class LoginFragment extends BaseFragment {
    private static final String TAG = "Velo";

    public static final String ARG_NOTICE = "velo.login.notice";
    public static final String NOTICE_KICKED = "kicked";
    public static final String NOTICE_EXPIRED = "expired";

    @NonNull
    public static Bundle createArgs(@NonNull String notice) {
        Bundle args = new Bundle();
        args.putString(ARG_NOTICE, notice);
        return args;
    }

    private EditText mUsername;
    private EditText mPassword;
    private TextView mSubmit;
    private TextView mError;
    private TextView mStatus;
    private View mProgress;
    private View mNotice;
    private TextView mNoticeTitle;
    private TextView mNoticeDesc;

    private AlertDialog mForcedPasswordDialog;
    private boolean mNavigated;
    private boolean mBusy;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_login;
    }

    @Override
    protected void initView(@NonNull View root) {
        mUsername = root.findViewById(R.id.login_username);
        mPassword = root.findViewById(R.id.login_password);
        mSubmit = root.findViewById(R.id.login_submit);
        mError = root.findViewById(R.id.login_error);
        mStatus = root.findViewById(R.id.login_status);
        mProgress = root.findViewById(R.id.login_progress);
        mNotice = root.findViewById(R.id.login_notice);
        mNoticeTitle = root.findViewById(R.id.login_notice_title);
        mNoticeDesc = root.findViewById(R.id.login_notice_desc);

        mSubmit.setOnClickListener(v -> submit());
        root.findViewById(R.id.login_forgot)
                .setOnClickListener(v -> toast("请联系管理员重置密码"));
        root.findViewById(R.id.login_notice_close)
                .setOnClickListener(v -> mNotice.setVisibility(View.GONE));

        mPassword.setOnEditorActionListener(
                (v, actionId, event) -> {
                    if (actionId == EditorInfo.IME_ACTION_DONE
                            || actionId == EditorInfo.IME_ACTION_GO) {
                        submit();
                        return true;
                    }
                    return false;
                });

        applyNoticeFromArgs();
        applyBottomInset(root);
        root.requestFocus();

        String cachedState = stateFromPayload(app().getLastAuthStatePayload());
        if (!cachedState.isEmpty()) {
            applyAuthState(cachedState);
        } else {
            setBusy(true, "正在启动…");
        }

        runWhenRuntimeReady(this::onRuntimeReady);
    }

    private void onRuntimeReady() {
        applyAuthState(currentAuthState());
        maybeRunDebugLogin();
    }

    private void applyBottomInset(View root) {
        root.setOnApplyWindowInsetsListener(
                (view, insets) -> {
                    int bottom;
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                        Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
                        bottom = bars.bottom;
                    } else {
                        bottom = insets.getSystemWindowInsetBottom();
                    }
                    view.setPadding(
                            view.getPaddingLeft(),
                            view.getPaddingTop(),
                            view.getPaddingRight(),
                            bottom);
                    return insets;
                });
    }

    private void applyNoticeFromArgs() {
        Bundle args = getArguments();
        String notice = args == null ? null : args.getString(ARG_NOTICE);
        if (NOTICE_KICKED.equals(notice)) {
            showNotice("你已在其他设备登录", "为了账号安全，请重新登录");
        } else if (NOTICE_EXPIRED.equals(notice)) {
            showNotice("登录已过期", "请重新登录以继续");
        } else {
            mNotice.setVisibility(View.GONE);
        }
    }

    private void showNotice(String title, String desc) {
        mNoticeTitle.setText(title);
        mNoticeDesc.setText(desc);
        mNotice.setVisibility(View.VISIBLE);
    }

    private void submit() {
        if (mBusy) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            showError("正在启动，请稍候");
            return;
        }
        String username = mUsername.getText().toString().trim();
        String password = mPassword.getText().toString();
        if (TextUtils.isEmpty(username) || TextUtils.isEmpty(password)) {
            showError("请输入账号和密码");
            return;
        }
        hideError();
        setBusy(true, "登录中…");
        runtime.login(
                username,
                password,
                app().getVeloDeviceId(),
                DeviceInfo.getDeviceName(),
                DeviceInfo.getPlatform());
    }

    private void applyAuthState(@Nullable String state) {
        if (state == null) {
            state = "";
        }
        switch (state) {
            case "logged_in":
                dismissForcedPasswordDialog();
                setBusy(false, "");
                navigateHome();
                break;
            case "password_change_required":
                setBusy(false, "");
                showForcedPasswordDialog();
                break;
            case "restoring":
                setBusy(true, "正在恢复登录状态…");
                break;
            case "authenticating":
                setBusy(true, "登录中…");
                break;
            case "logging_out":
                dismissForcedPasswordDialog();
                setBusy(true, "正在退出…");
                break;
            case "network_unavailable":
                setBusy(false, "");
                showError("网络不可用，请检查网络后重试");
                break;
            case "starting":
                setBusy(true, "正在启动…");
                break;
            case "logged_out":
            default:
                dismissForcedPasswordDialog();
                setBusy(false, "");
                break;
        }
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
            case "auth.state":
                applyAuthState(stateFromPayload(payload));
                break;
            case "auth.error":
                setBusy(false, "");
                showError(errorMessage(payload));
                break;
            case "auth.password.changed":
                dismissForcedPasswordDialog();
                toast("密码已修改");
                break;
            case "auth.password.error":
                toast(errorMessage(payload));
                break;
            default:
                break;
        }
    }

    private void navigateHome() {
        if (mNavigated) {
            return;
        }
        mNavigated = true;
        SessionExitState.clear();
        Intent homeIntent = new Intent(requireContext(), HomeActivity.class);
        Intent source = requireActivity().getIntent();
        if (source != null && source.hasExtra("velo_tab")) {
            homeIntent.putExtra("velo_tab", source.getStringExtra("velo_tab"));
        }
        startActivity(homeIntent);
        requireActivity().finish();
    }

    private void setBusy(boolean busy, String status) {
        mBusy = busy;
        mProgress.setVisibility(busy ? View.VISIBLE : View.GONE);
        mStatus.setText(status == null ? "" : status);
        mStatus.setVisibility(
                status != null && !status.isEmpty() ? View.VISIBLE : View.GONE);
        mUsername.setEnabled(!busy);
        mPassword.setEnabled(!busy);
        mSubmit.setEnabled(!busy);
        mSubmit.setAlpha(busy ? 0.6f : 1f);
    }

    private void showError(String message) {
        mError.setText(message);
        mError.setVisibility(View.VISIBLE);
    }

    private void hideError() {
        mError.setVisibility(View.GONE);
    }

    private String errorMessage(@Nullable String payload) {
        String code = "";
        String message = "";
        if (payload != null && !payload.isEmpty()) {
            try {
                JSONObject error = new JSONObject(payload);
                code = error.optString("code", "");
                message = error.optString("message", "");
            } catch (JSONException e) {
                VeloLog.w(TAG, "[velo.ui] bad auth error payload");
            }
        }
        switch (code) {
            case "invalid_credentials":
                return "账号或密码错误";
            case "invalid_old_password":
                return "当前密码错误";
            case "rate_limited":
                return "尝试过于频繁，请稍后再试";
            case "network_error":
                return "网络请求失败，请检查网络";
            case "storage_error":
                return "本地凭证保存失败，请重试";
            case "session_invalid":
                return "登录已失效，请重新登录";
            case "registration_disabled":
                return "注册已关闭，请联系管理员获取账号";
            case "password_change_required":
                return "请先修改初始密码";
            case "invalid_request":
                return "请求参数不合法";
            default:
                return message.isEmpty() ? "操作失败，请重试" : message;
        }
    }

    private void showForcedPasswordDialog() {
        if (mForcedPasswordDialog != null && mForcedPasswordDialog.isShowing()) {
            return;
        }
        Context context = requireContext();
        LinearLayout form = new LinearLayout(context);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(24), dp(8), dp(24), 0);

        EditText oldInput = passwordInput(context, "初始密码");
        EditText newInput = passwordInput(context, "新密码（至少 8 位）");
        EditText confirmInput = passwordInput(context, "再次输入新密码");
        form.addView(oldInput);
        form.addView(newInput);
        form.addView(confirmInput);

        AlertDialog dialog =
                new AlertDialog.Builder(context)
                        .setTitle("请修改初始密码")
                        .setMessage("首次登录或密码已被管理员重置，请设置新密码。")
                        .setView(form)
                        .setCancelable(false)
                        .setPositiveButton("确认修改", null)
                        .setNegativeButton(
                                "退出登录",
                                (d, which) -> {
                                    SessionExitState.markManualLogout();
                                    VeloRuntime runtime = runtime();
                                    if (runtime != null) {
                                        runtime.logout();
                                    }
                                })
                        .create();
        dialog.setOnShowListener(
                ignored ->
                        dialog.getButton(AlertDialog.BUTTON_POSITIVE)
                                .setOnClickListener(
                                        v -> {
                                            String oldPassword =
                                                    oldInput.getText().toString();
                                            String newPassword =
                                                    newInput.getText().toString();
                                            String confirmPassword =
                                                    confirmInput.getText().toString();
                                            if (oldPassword.isEmpty()
                                                    || newPassword.length() < 8) {
                                                toast("请输入初始密码，新密码至少 8 位");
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
                                        }));
        dialog.setOnDismissListener(ignored -> mForcedPasswordDialog = null);
        mForcedPasswordDialog = dialog;
        dialog.show();
    }

    private void dismissForcedPasswordDialog() {
        if (mForcedPasswordDialog != null && mForcedPasswordDialog.isShowing()) {
            mForcedPasswordDialog.dismiss();
        }
        mForcedPasswordDialog = null;
    }

    /** 保留 adb 调试入口：只有 login 模式，且每个进程只执行一次。 */
    private void maybeRunDebugLogin() {
        if (app().hasAuthDebugCommandExecuted()) {
            return;
        }
        Intent intent = requireActivity().getIntent();
        if (intent == null) {
            return;
        }
        String mode = intent.getStringExtra("velo_auth_mode");
        if (!"login".equals(mode)) {
            return;
        }
        String username = intent.getStringExtra("velo_auth_username");
        String password = intent.getStringExtra("velo_auth_password");
        if (username == null || password == null) {
            VeloLog.w(TAG, "[velo.auth] debug login: missing credentials");
            return;
        }
        app().markAuthDebugCommandExecuted();
        VeloLog.i(TAG, "[velo.auth] debug login user=" + username);
        mUsername.setText(username);
        mPassword.setText(password);
        submit();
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
