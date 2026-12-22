// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.content.Context;
import android.content.pm.PackageManager;

import org.chromium.base.ContextUtils;

/** Single source for the version shown in the UI, diagnostics, and crash reports. */
public final class VeloVersion {
    private static final String FALLBACK_VERSION = "1.1beta3";
    private static String sVersion;

    private VeloVersion() {}

    public static String get() {
        synchronized (VeloVersion.class) {
            if (sVersion != null) {
                return sVersion;
            }
            String version = "";
            try {
                Context context = ContextUtils.getApplicationContext();
                if (context != null) {
                    version =
                            context.getPackageManager()
                                    .getPackageInfo(context.getPackageName(), 0)
                                    .versionName;
                }
            } catch (PackageManager.NameNotFoundException | RuntimeException ignored) {
            }
            sVersion = version == null || version.trim().isEmpty()
                    ? FALLBACK_VERSION
                    : version.trim();
            return sVersion;
        }
    }
}
