// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

/** 本地开发服务端配置。设备通过 adb reverse tcp:8787 tcp:8787 访问。 */
public final class VeloConfigDebug {
    private static final String SERVER = "127.0.0.1:8787";

    private VeloConfigDebug() {}

    public static String getAuthBaseUrl() {
        return "http://" + SERVER;
    }

    public static String getSignalingUrl() {
        return "ws://" + SERVER + "/ws";
    }
}
