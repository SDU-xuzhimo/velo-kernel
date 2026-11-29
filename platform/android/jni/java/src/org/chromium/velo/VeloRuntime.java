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

    public VeloRuntime(String storageDir) {
        mNativeVeloRuntime =
                VeloRuntimeJni.get()
                        .create(
                                this,
                                VeloConfigDebug.getAuthBaseUrl(),
                                VeloConfigDebug.getSignalingUrl(),
                                storageDir);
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

    /** 平台网络状态变化；离线暂停重连，恢复在线立即重连。 */
    public void onNetworkChanged(boolean available) {
        VeloRuntimeJni.get().onNetworkChanged(mNativeVeloRuntime, available);
    }

    /** Activity 回到前台时调用，立即尝试重连。 */
    public void onAppForeground() {
        VeloRuntimeJni.get().onAppForeground(mNativeVeloRuntime);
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

    public void loadSessions() {
        VeloRuntimeJni.get().loadSessions(mNativeVeloRuntime);
    }

    public void revokeSession(String sessionId) {
        VeloRuntimeJni.get().revokeSession(mNativeVeloRuntime, sessionId);
    }

    public void logoutAll() {
        VeloRuntimeJni.get().logoutAll(mNativeVeloRuntime);
    }

    public void changePassword(String oldPassword, String newPassword) {
        VeloRuntimeJni.get()
                .changePassword(mNativeVeloRuntime, oldPassword, newPassword);
    }

    /** 打开文字频道；服务端 join 成功后通过 chat.channel.opened 通知 UI。 */
    public void openChannel(String channelId) {
        VeloRuntimeJni.get().openChannel(mNativeVeloRuntime, channelId);
    }

    /** 离开聊天界面（不退出频道成员关系）。 */
    public void closeChannel() {
        VeloRuntimeJni.get().closeChannel(mNativeVeloRuntime);
    }

    /** 创建频道；kind 为 text 或 voice。 */
    public void createChannel(String name, String kind) {
        VeloRuntimeJni.get().createChannel(mNativeVeloRuntime, name, kind);
    }

    /** 启动通用文件上传，返回本地 upload id。 */
    public long startUpload(
            String filePath,
            String displayName,
            String mime,
            String sha256,
            long sizeBytes) {
        return VeloRuntimeJni.get()
                .startUpload(
                        mNativeVeloRuntime,
                        filePath,
                        displayName,
                        mime,
                        sha256,
                        sizeBytes);
    }

    /** 启动通用文件下载，返回本地 download id。 */
    public long startDownload(
            String fileId,
            String contentUrl,
            String displayName,
            String mime,
            String kind,
            String sha256,
            long sizeBytes,
            String destinationPath) {
        return startDownload(
                fileId,
                contentUrl,
                displayName,
                mime,
                kind,
                sha256,
                sizeBytes,
                destinationPath,
                /* cache= */ false);
    }

    public long startDownload(
            String fileId,
            String contentUrl,
            String displayName,
            String mime,
            String kind,
            String sha256,
            long sizeBytes,
            String destinationPath,
            boolean cache) {
        return VeloRuntimeJni.get()
                .startDownload(
                        mNativeVeloRuntime,
                        fileId,
                        contentUrl,
                        displayName,
                        mime,
                        kind,
                        sha256,
                        sizeBytes,
                        destinationPath,
                        cache);
    }

    /** 只提供 file_id，由下载库解析元数据并写入默认缓存目录。 */
    public long startCachedDownload(String fileId) {
        return VeloRuntimeJni.get()
                .startCachedDownload(mNativeVeloRuntime, fileId);
    }

    public void retryDownload(long downloadId) {
        VeloRuntimeJni.get().retryDownload(mNativeVeloRuntime, downloadId);
    }

    public void cancelDownload(long downloadId) {
        VeloRuntimeJni.get().cancelDownload(mNativeVeloRuntime, downloadId);
    }

    /** 删除当前频道中的一条消息。 */
    public void deleteMessage(String messageId) {
        VeloRuntimeJni.get().deleteMessage(mNativeVeloRuntime, messageId);
    }

    /** 调试/早期联调用：向当前文字频道发送文本。 */
    public void sendChatMessage(String body) {
        VeloRuntimeJni.get().sendChatMessage(mNativeVeloRuntime, body);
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
        long create(
                VeloRuntime caller,
                String authBaseUrl,
                String signalingUrl,
                String storageDir);

        void start(long handle);

        void stop(long handle);

        void onNetworkChanged(long handle, boolean available);

        void onAppForeground(long handle);

        String getState(long handle);

        String ping(long handle, String message);

        void fetch(long handle, int requestId, String url);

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

        void loadSessions(long handle);

        void revokeSession(long handle, String sessionId);

        void logoutAll(long handle);

        void changePassword(long handle, String oldPassword, String newPassword);

        void openChannel(long handle, String channelId);

        void closeChannel(long handle);

        void createChannel(long handle, String name, String kind);

        void sendChatMessage(long handle, String body);

        void deleteMessage(long handle, String messageId);

        long startUpload(
                long handle,
                String filePath,
                String displayName,
                String mime,
                String sha256,
                long sizeBytes);

        long startDownload(
                long handle,
                String fileId,
                String contentUrl,
                String displayName,
                String mime,
                String kind,
                String sha256,
                long sizeBytes,
                String destinationPath,
                boolean cache);

        long startCachedDownload(long handle, String fileId);

        void retryDownload(long handle, long downloadId);

        void cancelDownload(long handle, long downloadId);

        String getAuthState(long handle);

        void destroy(long handle);
    }
}
