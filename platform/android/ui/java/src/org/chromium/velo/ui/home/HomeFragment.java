// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.home;

import android.content.res.ColorStateList;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.activity.OnBackPressedCallback;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentManager;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.ui.BaseFragment;
import org.chromium.velo.ui.NewPageActivity;
import org.chromium.velo.ui.SessionExitState;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** 首页壳：底部两个 Tab，内容交给 ChannelListFragment / ProfileFragment。 */
public class HomeFragment extends BaseFragment {
    private static final String TAG = "Velo";
    private static final String TAG_CHANNELS = "home.channels";
    private static final String TAG_PROFILE = "home.profile";

    private static final int TAB_CHANNELS = 0;
    private static final int TAB_PROFILE = 1;
    private static final String STATE_SELECTED_TAB = "home.selected_tab";

    private Fragment mChannelsFragment;
    private Fragment mProfileFragment;
    private int mSelectedTab = TAB_CHANNELS;
    private boolean mRedirectingToLogin;

    private FrameLayout mChannelsIconBox;
    private FrameLayout mProfileIconBox;
    private ImageView mChannelsIcon;
    private ImageView mProfileIcon;
    private TextView mChannelsLabel;
    private TextView mProfileLabel;
    private TextView mChannelsBadge;

    private void applyBottomNavInsets(View root) {
        View nav = root.findViewById(R.id.home_bottom_nav);
        nav.setOnApplyWindowInsetsListener(
                (view, insets) -> {
                    int bottom;
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                        Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
                        bottom = bars.bottom;
                    } else {
                        bottom = insets.getSystemWindowInsetBottom();
                    }
                    ViewGroup.LayoutParams params = view.getLayoutParams();
                    int targetHeight = dp(66) + bottom;
                    if (params.height != targetHeight) {
                        params.height = targetHeight;
                        view.setLayoutParams(params);
                    }
                    view.setPadding(
                            view.getPaddingLeft(),
                            view.getPaddingTop(),
                            view.getPaddingRight(),
                            bottom);
                    return insets;
                });
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }

    @Override
    public void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (savedInstanceState != null) {
            mSelectedTab = savedInstanceState.getInt(STATE_SELECTED_TAB, TAB_CHANNELS);
        }
    }

    @Override
    public void onSaveInstanceState(@NonNull Bundle outState) {
        super.onSaveInstanceState(outState);
        outState.putInt(STATE_SELECTED_TAB, mSelectedTab);
    }

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_home;
    }

    @Override
    protected void initView(@NonNull View root) {
        mChannelsIconBox = root.findViewById(R.id.tab_channels_icon_box);
        mProfileIconBox = root.findViewById(R.id.tab_profile_icon_box);
        mChannelsIcon = root.findViewById(R.id.tab_channels_icon);
        mProfileIcon = root.findViewById(R.id.tab_profile_icon);
        mChannelsLabel = root.findViewById(R.id.tab_channels_label);
        mProfileLabel = root.findViewById(R.id.tab_profile_label);
        mChannelsBadge = root.findViewById(R.id.tab_channels_badge);

        root.findViewById(R.id.tab_channels).setOnClickListener(v -> selectTab(TAB_CHANNELS));
        root.findViewById(R.id.tab_profile).setOnClickListener(v -> selectTab(TAB_PROFILE));
        applyBottomNavInsets(root);

        FragmentManager fm = getChildFragmentManager();
        mChannelsFragment = fm.findFragmentByTag(TAG_CHANNELS);
        mProfileFragment = fm.findFragmentByTag(TAG_PROFILE);
        if (mChannelsFragment == null) {
            mChannelsFragment = new ChannelListFragment();
            fm.beginTransaction()
                    .add(R.id.home_tab_content, mChannelsFragment, TAG_CHANNELS)
                    .commitNow();
        }
        if (mProfileFragment == null) {
            mProfileFragment = new ProfileFragment();
            fm.beginTransaction()
                    .add(R.id.home_tab_content, mProfileFragment, TAG_PROFILE)
                    .commitNow();
        }
        selectTab(mSelectedTab);
        maybeSelectDebugTab();

        requireActivity()
                .getOnBackPressedDispatcher()
                .addCallback(
                        getViewLifecycleOwner(),
                        new OnBackPressedCallback(true) {
                            @Override
                            public void handleOnBackPressed() {
                                if (mSelectedTab != TAB_CHANNELS) {
                                    selectTab(TAB_CHANNELS);
                                } else {
                                    setEnabled(false);
                                    requireActivity()
                                            .getOnBackPressedDispatcher()
                                            .onBackPressed();
                                }
                            }
                        });
    }

    @Override
    public void onStart() {
        super.onStart();
        handleSignalingState(app().getLastSignalingStateJson());
        updateChannelBadge(app().getLastRoomChannelsJson());
        if ("logged_out".equals(currentAuthState())) {
            scheduleRedirectToLogin();
        }
    }

    public void selectProfile() {
        selectTab(TAB_PROFILE);
    }

    /** adb 调试入口：--es velo_tab profile。 */
    private void maybeSelectDebugTab() {
        if (getActivity() == null || getActivity().getIntent() == null) {
            return;
        }
        String tab = getActivity().getIntent().getStringExtra("velo_tab");
        if ("profile".equals(tab)) {
            selectTab(TAB_PROFILE);
        } else if ("channels".equals(tab)) {
            selectTab(TAB_CHANNELS);
        }

        String textChannelId =
                getActivity().getIntent().getStringExtra("velo_text_channel_id");
        if (textChannelId != null && !textChannelId.isEmpty()) {
            Bundle args = new Bundle();
            args.putString(TextChannelFragment.ARG_CHANNEL_ID, textChannelId);
            args.putString(
                    TextChannelFragment.ARG_CHANNEL_NAME,
                    getActivity()
                            .getIntent()
                            .getStringExtra("velo_text_channel_name"));
            String debugText =
                    getActivity().getIntent().getStringExtra("velo_send_text");
            if (debugText != null) {
                args.putString("velo_send_text", debugText);
            }
            NewPageActivity.start(
                    requireActivity(), TextChannelFragment.class, args);
        }
    }

    private void selectTab(int tab) {
        if (mChannelsFragment == null || mProfileFragment == null) {
            return;
        }
        mSelectedTab = tab;
        FragmentManager fm = getChildFragmentManager();
        if (fm.isStateSaved()) {
            return;
        }
        if (tab == TAB_CHANNELS) {
            fm.beginTransaction()
                    .show(mChannelsFragment)
                    .hide(mProfileFragment)
                    .commitAllowingStateLoss();
        } else {
            fm.beginTransaction()
                    .show(mProfileFragment)
                    .hide(mChannelsFragment)
                    .commitAllowingStateLoss();
        }
        updateTabStyles();
    }

    private void updateTabStyles() {
        boolean channels = mSelectedTab == TAB_CHANNELS;
        mChannelsIconBox.setBackgroundResource(
                channels ? R.drawable.bg_tab_selected : android.R.color.transparent);
        mProfileIconBox.setBackgroundResource(
                channels ? android.R.color.transparent : R.drawable.bg_tab_selected);
        tint(mChannelsIcon, channels ? R.color.sk_primary : R.color.sk_muted);
        tint(mProfileIcon, channels ? R.color.sk_muted : R.color.sk_primary);
        mChannelsLabel.setTextColor(
                requireContext().getColor(channels ? R.color.sk_primary : R.color.sk_muted));
        mProfileLabel.setTextColor(
                requireContext().getColor(channels ? R.color.sk_muted : R.color.sk_primary));
        mChannelsLabel.setTextSize(10);
        mProfileLabel.setTextSize(10);
        mChannelsLabel.setTypeface(null, channels ? android.graphics.Typeface.BOLD : 0);
        mProfileLabel.setTypeface(null, channels ? 0 : android.graphics.Typeface.BOLD);
    }

    private void tint(ImageView view, int colorRes) {
        view.setImageTintList(ColorStateList.valueOf(requireContext().getColor(colorRes)));
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        switch (type) {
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
            case "room.channels":
                updateChannelBadge(payload);
                break;
            default:
                break;
        }
    }

    private void updateChannelBadge(@Nullable String payload) {
        if (mChannelsBadge == null) {
            return;
        }
        int unread = 0;
        if (payload != null && !payload.isEmpty()) {
            try {
                JSONArray channels = new JSONObject(payload).optJSONArray("channels");
                if (channels != null) {
                    for (int i = 0; i < channels.length(); i++) {
                        JSONObject channel = channels.optJSONObject(i);
                        if (channel == null) {
                            continue;
                        }
                        if ("text".equals(channel.optString("kind", "text"))) {
                            unread += channel.optInt("unread_count", 0);
                        }
                    }
                }
            } catch (JSONException e) {
                VeloLog.w(TAG, "[velo.ui] bad room.channels payload");
            }
        }
        if (unread > 0) {
            mChannelsBadge.setVisibility(View.VISIBLE);
            mChannelsBadge.setText(unread > 99 ? "99+" : String.valueOf(unread));
        } else {
            mChannelsBadge.setVisibility(View.GONE);
        }
    }

    private void handleSignalingState(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject state = new JSONObject(payload);
            if (state.optInt("code", 0) == 4001) {
                SessionExitState.markKicked();
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad signaling.state payload");
        }
    }

    private static String errorCode(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return "";
        }
        try {
            return new JSONObject(payload).optString("code", "");
        } catch (JSONException e) {
            return "";
        }
    }

    /**
     * auth.state 与 auth.error 是两次分发，延迟到下一帧再跳转，确保 session_invalid 原因已经落袋。
     */
    private void scheduleRedirectToLogin() {
        if (mRedirectingToLogin || getView() == null) {
            return;
        }
        mRedirectingToLogin = true;
        getView().post(this::redirectToLogin);
    }

    private void redirectToLogin() {
        if (!isAdded() || getActivity() == null || getActivity().isFinishing()) {
            return;
        }
        String notice = SessionExitState.consumeNotice();
        NewPageActivity.startLogin(requireActivity(), notice);
    }
}
