// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.atomic.AtomicInteger;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

/**
 * Java facade for the native Velo runtime.
 *
 * <p>The native side owns the actual state machine (velo::core); this class only
 * forwards commands across the JNI boundary and receives events pushed back from
 * native code. It is process-scoped: the runtime outlives any single Activity.
 */
@JNINamespace("velo")
public class VeloRuntime {
    /** Receives asynchronous events pushed from the native runtime. */
    public interface EventListener {
        void onEvent(String type, String payload);
    }

    private long mNativeVeloRuntime;
    private final CopyOnWriteArrayList<EventListener> mListeners = new CopyOnWriteArrayList<>();
    private final AtomicInteger mNextRequestId = new AtomicInteger(1);
    private final AtomicInteger mNextConnectionId = new AtomicInteger(1);

    public VeloRuntime() {
        mNativeVeloRuntime = VeloRuntimeJni.get().create(this);
    }

    /** 注册事件监听者；Activity 重建时重新注册即可。 */
    public void addEventListener(EventListener listener) {
        if (listener != null) {
            mListeners.addIfAbsent(listener);
        }
    }

    public void removeEventListener(EventListener listener) {
        mListeners.remove(listener);
    }

    public void start() {
        VeloRuntimeJni.get().start(mNativeVeloRuntime);
    }

    public void stop() {
        VeloRuntimeJni.get().stop(mNativeVeloRuntime);
    }

    /**
     * 返回 native runtime 的当前状态，供 Activity 重建后恢复 UI。
     * 当前为 "running"/"stopped"，后续会扩展为登录态。
     */
    public String getState() {
        if (mNativeVeloRuntime == 0) return "destroyed";
        return VeloRuntimeJni.get().getState(mNativeVeloRuntime);
    }

    /** Round-trips a string through the C++ core. Returns e.g. "pong:<message>". */
    public String ping(String message) {
        return VeloRuntimeJni.get().ping(mNativeVeloRuntime, message);
    }

    /**
     * 发起一次应用级 HTTP GET，返回用于关联 "net.http.response" 事件的 request id。
     */
    public int fetch(String url) {
        int requestId = mNextRequestId.getAndIncrement();
        VeloRuntimeJni.get().fetch(mNativeVeloRuntime, requestId, url);
        return requestId;
    }

    /**
     * 建立 WebSocket 连接，返回用于关联 net.ws.* 事件的 connection id。
     */
    public int connectWebSocket(String url) {
        int connectionId = mNextConnectionId.getAndIncrement();
        VeloRuntimeJni.get().connectWebSocket(mNativeVeloRuntime, connectionId, url);
        return connectionId;
    }

    /** 发送一条文本消息；连接尚未建立时会排队。 */
    public void sendWebSocketText(int connectionId, String text) {
        VeloRuntimeJni.get().sendWebSocketText(mNativeVeloRuntime, connectionId, text);
    }

    // ---------------------------------------------------------------------
    // 认证（A2）
    // ---------------------------------------------------------------------

    public void restoreSession() {
        VeloRuntimeJni.get().restoreSession(mNativeVeloRuntime);
    }

    public void login(
            String username,
            String password,
            String deviceId,
            String deviceName,
            String platform) {
        VeloRuntimeJni.get()
                .login(
                        mNativeVeloRuntime,
                        username,
                        password,
                        deviceId,
                        deviceName,
                        platform);
    }

    public void register(
            String username,
            String password,
            String deviceId,
            String deviceName,
            String platform) {
        VeloRuntimeJni.get()
                .register(
                        mNativeVeloRuntime,
                        username,
                        password,
                        deviceId,
                        deviceName,
                        platform);
    }

    public void logout() {
        VeloRuntimeJni.get().logout(mNativeVeloRuntime);
    }

    /** 当前登录态，如 logged_out / restoring / logged_in。 */
    public String getAuthState() {
        if (mNativeVeloRuntime == 0) return "destroyed";
        return VeloRuntimeJni.get().getAuthState(mNativeVeloRuntime);
    }

    /** Releases the native object. Safe to call more than once. */
    public void destroy() {
        if (mNativeVeloRuntime == 0) return;
        VeloRuntimeJni.get().destroy(mNativeVeloRuntime);
        mNativeVeloRuntime = 0;
        mListeners.clear();
    }

    @CalledByNative
    private void onEvent(String type, String payload) {
        for (EventListener listener : mListeners) {
            listener.onEvent(type, payload);
        }
    }

    @NativeMethods
    interface Natives {
        long create(VeloRuntime caller);

        void start(long handle);

        void stop(long handle);

        String getState(long handle);

        String ping(long handle, String message);

        void fetch(long handle, int requestId, String url);

        void connectWebSocket(long handle, int connectionId, String url);

        void sendWebSocketText(long handle, int connectionId, String text);

        void restoreSession(long handle);

        void login(
                long handle,
                String username,
                String password,
                String deviceId,
                String deviceName,
                String platform);

        void register(
                long handle,
                String username,
                String password,
                String deviceId,
                String deviceName,
                String platform);

        void logout(long handle);

        String getAuthState(long handle);

        void destroy(long handle);
    }
}
