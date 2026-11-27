// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

/**
 * 服务端地址集中配置。
 *
 * <p>生产默认指向 Tailscale MagicDNS；本地调试可显式传入
 * {@code http://127.0.0.1:8787}，配合 {@code adb reverse tcp:8787 tcp:8787}。
 */
public final class VeloConfig {
    private static final String DEFAULT_SERVER = "https://velo-server.tailed766f.ts.net";

    private static volatile String sServer = DEFAULT_SERVER;

    private VeloConfig() {}

    public static String getServer() {
        return sServer;
    }

    public static String getAuthBaseUrl() {
        return stripTrailingSlash(ensureScheme(sServer));
    }

    public static String getSignalingUrl() {
        String base = getAuthBaseUrl();
        if (base.startsWith("https://")) {
            return "wss://" + base.substring("https://".length()) + "/ws";
        }
        if (base.startsWith("http://")) {
            return "ws://" + base.substring("http://".length()) + "/ws";
        }
        return "wss://" + base + "/ws";
    }

    /** 调试/测试用；生产地址由默认配置或构建配置决定。 */
    public static void setServerForTesting(String server) {
        if (server != null && !server.trim().isEmpty()) {
            sServer = server.trim();
        }
    }

    private static String ensureScheme(String server) {
        if (server.startsWith("http://") || server.startsWith("https://")) {
            return server;
        }
        return "https://" + server;
    }

    private static String stripTrailingSlash(String value) {
        String result = value;
        while (result.endsWith("/")) {
            result = result.substring(0, result.length() - 1);
        }
        return result;
    }
}
