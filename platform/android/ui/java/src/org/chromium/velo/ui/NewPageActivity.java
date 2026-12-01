// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.text.TextUtils;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;

import org.chromium.velo.ui.login.LoginFragment;

/**
 * 二级页 / 登录页的统一承载 Activity。
 *
 * <p>页面不再各自新建 Activity 类，而是通过 Intent 指定入口 Fragment：
 *
 * <pre>
 * NewPageActivity.start(context, TextChannelFragment.class, args);
 * </pre>
 *
 * <p>作为启动页且未指定 Fragment 时，默认先进入闪屏页。
 */
public class NewPageActivity extends BaseActivity {
    public static final String EXTRA_FRAGMENT = "velo.page.fragment";
    public static final String EXTRA_FRAGMENT_ARGS = "velo.page.args";

    @NonNull
    @Override
    protected Fragment createFragment() {
        Intent intent = getIntent();
        String className = intent == null ? null : intent.getStringExtra(EXTRA_FRAGMENT);
        Fragment fragment;
        if (TextUtils.isEmpty(className)) {
            fragment = new SplashFragment();
        } else {
            fragment = instantiateFragment(className);
        }
        Bundle args = intent == null ? null : intent.getBundleExtra(EXTRA_FRAGMENT_ARGS);
        if (args != null) {
            fragment.setArguments(args);
        }
        return fragment;
    }

    @NonNull
    private static Fragment instantiateFragment(@NonNull String className) {
        try {
            Class<?> clazz = Class.forName(className);
            return (Fragment) clazz.getDeclaredConstructor().newInstance();
        } catch (ReflectiveOperationException e) {
            throw new IllegalArgumentException("Invalid page fragment: " + className, e);
        }
    }

    public static void start(
            @NonNull Context context,
            @NonNull Class<? extends Fragment> fragmentClass) {
        start(context, fragmentClass, null);
    }

    public static void start(
            @NonNull Context context,
            @NonNull Class<? extends Fragment> fragmentClass,
            @Nullable Bundle args) {
        Intent intent = new Intent(context, NewPageActivity.class);
        intent.putExtra(EXTRA_FRAGMENT, fragmentClass.getName());
        if (args != null) {
            intent.putExtra(EXTRA_FRAGMENT_ARGS, args);
        }
        if (!(context instanceof Activity)) {
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        }
        context.startActivity(intent);
    }

    /** 登录态失效时清空任务栈，回到登录页。 */
    public static void startLogin(@NonNull Activity activity, @Nullable String notice) {
        startLogin(activity, notice, /* source= */ null);
    }

    /** 登录页跳转，并把调试 Intent extras 带到新 Activity。 */
    public static void startLogin(
            @NonNull Activity activity,
            @Nullable String notice,
            @Nullable Intent source) {
        Intent intent = new Intent(activity, NewPageActivity.class);
        intent.putExtra(EXTRA_FRAGMENT, LoginFragment.class.getName());
        if (notice != null) {
            intent.putExtra(EXTRA_FRAGMENT_ARGS, LoginFragment.createArgs(notice));
        }
        if (source != null && source.getExtras() != null) {
            Bundle extras = new Bundle(source.getExtras());
            extras.remove(EXTRA_FRAGMENT);
            extras.remove(EXTRA_FRAGMENT_ARGS);
            intent.putExtras(extras);
        }
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        activity.startActivity(intent);
        activity.finish();
    }
}
