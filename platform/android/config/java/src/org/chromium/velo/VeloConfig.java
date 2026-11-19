// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

/**
 * 服务端地址集中配置。
 *
 * <p>当前默认指向本机 dev server（配合 {@code adb reverse tcp:8787 tcp:8787}）。
 * 后续可替换为 BuildConfig / 环境配置 / 用户设置，而不需要改 native 代码。
 */
public final class VeloConfig {
    private static final String DEFAULT_SERVER = "127.0.0.1:8787";

    private static volatile String sServer = DEFAULT_SERVER;

    private VeloConfig() {}

    public static String getServer() {
        return sServer;
    }

    public static String getAuthBaseUrl() {
        return "http://" + sServer;
    }

    public static String getSignalingUrl() {
        return "ws://" + sServer + "/ws";
    }

    /** 调试/测试用；正式版本应由构建配置或远端配置决定。 */
    public static void setServerForTesting(String server) {
        if (server != null && !server.isEmpty()) {
            sServer = server;
        }
    }
}
