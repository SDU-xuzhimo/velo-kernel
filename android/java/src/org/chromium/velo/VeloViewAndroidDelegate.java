// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.view.ViewGroup;

import org.chromium.ui.base.ViewAndroidDelegate;

/** Minimal {@link ViewAndroidDelegate} for Velo's ContentView. */
public class VeloViewAndroidDelegate extends ViewAndroidDelegate {
    public VeloViewAndroidDelegate(ViewGroup containerView) {
        super(containerView);
    }
}
