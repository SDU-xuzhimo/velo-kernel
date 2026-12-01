// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.about;

import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.view.View;

import androidx.annotation.NonNull;

import org.chromium.velo.R;
import org.chromium.velo.ui.BaseFragment;

/** 关于 SKTalk。静态版本信息和项目入口。 */
public class AboutFragment extends BaseFragment {
    private static final String PROJECT_URL =
            "https://github.com/SDU-xuzhimo/velo-kernel";

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_about;
    }

    @Override
    protected void initView(@NonNull View root) {
        setupPageHeader(root, "关于 SKTalk", null);

        root.findViewById(R.id.about_update_row)
                .setOnClickListener(v -> toast("暂时由管理员分发"));
        root.findViewById(R.id.about_project_row)
                .setOnClickListener(v -> openProjectPage());
        root.findViewById(R.id.about_upload_logs)
                .setOnClickListener(v -> toast("日志上传功能即将接入"));
    }

    private void openProjectPage() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(PROJECT_URL)));
        } catch (ActivityNotFoundException e) {
            toast("没有可以打开链接的应用");
        }
    }
}
