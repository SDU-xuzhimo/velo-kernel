// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.account;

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

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/** 登录设备页：展示当前账号的活跃 Session，并支持下线其他设备。 */
public class DeviceListFragment extends BaseFragment {
    private static final String TAG = "Velo";

    private LinearLayout mCurrentContainer;
    private LinearLayout mOtherContainer;
    private TextView mLoading;
    private TextView mEmpty;
    private TextView mRefresh;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_device_list;
    }

    @Override
    protected void initView(@NonNull View root) {
        setupPageHeader(root, "登录设备", "管理当前账号的登录状态");
        mCurrentContainer = root.findViewById(R.id.current_device_container);
        mOtherContainer = root.findViewById(R.id.other_devices_container);
        mLoading = root.findViewById(R.id.device_loading);
        mEmpty = root.findViewById(R.id.device_empty);
        mRefresh = root.findViewById(R.id.device_refresh);

        mRefresh.setOnClickListener(v -> loadSessions());
        root.findViewById(R.id.device_security_link)
                .setOnClickListener(
                        v ->
                                NewPageActivity.start(
                                        requireActivity(), AccountSecurityFragment.class));
    }

    @Override
    public void onStart() {
        super.onStart();
        loadSessions();
    }

    private void loadSessions() {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            showLoading(true);
            runWhenRuntimeReady(this::loadSessions);
            return;
        }
        if (!"logged_in".equals(currentAuthState())) {
            // 冷启动恢复 Session 期间先等 auth.state=logged_in，再请求设备列表。
            showLoading(true);
            return;
        }
        showLoading(true);
        runtime.loadSessions();
    }

    private void showLoading(boolean loading) {
        if (mLoading != null) {
            mLoading.setVisibility(loading ? View.VISIBLE : View.GONE);
        }
        if (mRefresh != null) {
            mRefresh.setAlpha(loading ? 0.5f : 1f);
            mRefresh.setEnabled(!loading);
        }
        if (loading) {
            if (mEmpty != null) {
                mEmpty.setVisibility(View.GONE);
            }
        }
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if (handleSessionEndEvent(type, payload)) {
            return;
        }
        switch (type) {
            case "auth.state":
                if ("logged_in".equals(stateFromPayload(payload))) {
                    loadSessions();
                }
                break;
            case "auth.sessions":
                renderSessions(payload);
                break;
            case "auth.sessions.error":
                showLoading(false);
                if (mEmpty != null) {
                    mEmpty.setText("设备列表加载失败，请点击刷新重试");
                    mEmpty.setVisibility(View.VISIBLE);
                }
                toast("设备列表加载失败");
                break;
            case "auth.session.revoked":
                toast("设备已下线");
                loadSessions();
                break;
            default:
                break;
        }
    }

    private void renderSessions(@Nullable String payload) {
        showLoading(false);
        if (mCurrentContainer == null || mOtherContainer == null || payload == null) {
            return;
        }
        mCurrentContainer.removeAllViews();
        mOtherContainer.removeAllViews();

        int total = 0;
        int others = 0;
        try {
            JSONArray sessions = new JSONObject(payload).optJSONArray("sessions");
            if (sessions != null) {
                for (int i = 0; i < sessions.length(); i++) {
                    JSONObject session = sessions.optJSONObject(i);
                    if (session == null) {
                        continue;
                    }
                    total++;
                    boolean current = session.optBoolean("current", false);
                    View row = buildDeviceRow(session, current);
                    if (current) {
                        mCurrentContainer.addView(row);
                    } else {
                        mOtherContainer.addView(row);
                        others++;
                    }
                }
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad auth.sessions payload");
        }

        if (mEmpty != null) {
            if (total == 0) {
                mEmpty.setText("暂无登录设备");
                mEmpty.setVisibility(View.VISIBLE);
            } else if (others == 0) {
                mEmpty.setText("没有其他登录设备");
                mEmpty.setVisibility(View.VISIBLE);
            } else {
                mEmpty.setVisibility(View.GONE);
            }
        }
    }

    private View buildDeviceRow(JSONObject session, boolean current) {
        LayoutInflater inflater = LayoutInflater.from(requireContext());
        View row = inflater.inflate(R.layout.item_device, mOtherContainer, false);

        String name = session.optString("device_name", "");
        if (name.isEmpty()) {
            name = session.optString("device_id", "未知设备");
        }
        String platform = platformLabel(session.optString("platform", ""));
        long lastUsed = (long) session.optDouble("last_used_at", 0);

        TextView nameView = row.findViewById(R.id.device_name);
        TextView metaView = row.findViewById(R.id.device_meta);
        TextView actionView = row.findViewById(R.id.device_action);
        ImageView iconView = row.findViewById(R.id.device_icon);
        String rawPlatform = session.optString("platform", "");
        iconView.setImageResource(
                "windows".equals(rawPlatform)
                        ? R.drawable.ic_monitor
                        : ("android".equals(rawPlatform)
                                ? R.drawable.ic_phone
                                : R.drawable.ic_devices));
        View statusRow = row.findViewById(R.id.device_status_row);
        TextView statusView = row.findViewById(R.id.device_status);

        nameView.setText(name);
        if (current) {
            metaView.setText(platform.isEmpty() ? "本次登录设备" : platform + " · 本次登录设备");
            statusRow.setVisibility(View.VISIBLE);
            statusView.setText("在线");
            actionView.setText("当前设备");
            actionView.setBackgroundResource(R.drawable.bg_chip);
            actionView.setTextColor(requireContext().getColor(R.color.sk_primary));
            actionView.setClickable(false);
            iconView.setImageTintList(
                    android.content.res.ColorStateList.valueOf(
                            requireContext().getColor(R.color.sk_primary)));
        } else {
            metaView.setText(
                    platform.isEmpty()
                            ? "最后活跃 " + relativeTime(lastUsed)
                            : platform + " · 最后活跃 " + relativeTime(lastUsed));
            statusRow.setVisibility(View.GONE);
            actionView.setText("下线");
            actionView.setBackgroundResource(R.drawable.bg_pill_danger);
            actionView.setTextColor(requireContext().getColor(R.color.sk_danger));
            iconView.setImageTintList(
                    android.content.res.ColorStateList.valueOf(
                            requireContext().getColor(R.color.sk_muted)));
            final String sessionId = session.optString("id", "");
            final String sessionName = name;
            actionView.setOnClickListener(v -> confirmRevoke(sessionId, sessionName));
        }
        return row;
    }

    private void confirmRevoke(String sessionId, String deviceName) {
        new AlertDialog.Builder(requireContext())
                .setMessage("下线设备「" + deviceName + "」？")
                .setPositiveButton(
                        "下线",
                        (dialog, which) -> {
                            VeloRuntime runtime = runtime();
                            if (runtime != null && !sessionId.isEmpty()) {
                                runtime.revokeSession(sessionId);
                            }
                        })
                .setNegativeButton("取消", null)
                .show();
    }

    private static String platformLabel(String platform) {
        if ("android".equals(platform)) {
            return "Android";
        }
        if ("windows".equals(platform)) {
            return "Windows";
        }
        return platform;
    }

    private static String relativeTime(long timestampMs) {
        if (timestampMs <= 0) {
            return "未知";
        }
        long diff = System.currentTimeMillis() - timestampMs;
        if (diff < 60_000) {
            return "刚刚";
        }
        if (diff < 3_600_000) {
            return Math.max(1, diff / 60_000) + " 分钟前";
        }
        if (diff < 86_400_000) {
            return Math.max(1, diff / 3_600_000) + " 小时前";
        }
        if (diff < 172_800_000) {
            return "昨天 "
                    + new SimpleDateFormat("HH:mm", Locale.getDefault())
                            .format(new Date(timestampMs));
        }
        return new SimpleDateFormat("M月d日 HH:mm", Locale.getDefault())
                .format(new Date(timestampMs));
    }
}
