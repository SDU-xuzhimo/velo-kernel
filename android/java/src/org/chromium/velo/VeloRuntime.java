// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import java.util.concurrent.atomic.AtomicInteger;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;
import org.jni_zero.NativeMethods;

/**
 * Java facade for the native Velo runtime.
 *
 * <p>The native side owns the actual state machine (velo::core); this class only
 * forwards commands across the JNI boundary and receives events pushed back from
 * native code. It is the single Java entry point into Velo's C++ core.
 */
@JNINamespace("velo")
public class VeloRuntime {
    /** Receives asynchronous events pushed from the native runtime. */
    public interface EventListener {
        void onEvent(String type, String payload);
    }

    private long mNativeVeloRuntime;
    private final EventListener mListener;
    private final AtomicInteger mNextRequestId = new AtomicInteger(1);
    private final AtomicInteger mNextConnectionId = new AtomicInteger(1);

    public VeloRuntime(EventListener listener) {
        mListener = listener;
        mNativeVeloRuntime = VeloRuntimeJni.get().create(this);
    }

    public void start() {
        VeloRuntimeJni.get().start(mNativeVeloRuntime);
    }

    public void stop() {
        VeloRuntimeJni.get().stop(mNativeVeloRuntime);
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

    /** 仅用于阶段 2 验证：从后台线程触发一次事件，确认回调被切回 UI 线程。 */
    public void simulateBackgroundEvent(String type, String payload) {
        VeloRuntimeJni.get().postEventFromBackground(mNativeVeloRuntime, type, payload);
    }

    /** Releases the native object. Safe to call more than once. */
    public void destroy() {
        if (mNativeVeloRuntime == 0) return;
        VeloRuntimeJni.get().destroy(mNativeVeloRuntime);
        mNativeVeloRuntime = 0;
    }

    @CalledByNative
    private void onEvent(String type, String payload) {
        if (mListener != null) {
            mListener.onEvent(type, payload);
        }
    }

    @NativeMethods
    interface Natives {
        long create(VeloRuntime caller);

        void start(long handle);

        void stop(long handle);

        String ping(long handle, String message);

        void fetch(long handle, int requestId, String url);

        void connectWebSocket(long handle, int connectionId, String url);

        void sendWebSocketText(long handle, int connectionId, String text);

        void postEventFromBackground(long handle, String type, String payload);

        void destroy(long handle);
    }
}
