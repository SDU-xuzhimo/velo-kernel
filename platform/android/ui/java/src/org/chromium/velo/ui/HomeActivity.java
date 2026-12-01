// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;

import org.chromium.velo.ui.home.HomeFragment;

/** 首页。只负责承载 HomeFragment，频道 / 我的两个 Tab 都在 Fragment 内完成。 */
public class HomeActivity extends BaseActivity {
    @NonNull
    @Override
    protected Fragment createFragment() {
        return new HomeFragment();
    }
}
