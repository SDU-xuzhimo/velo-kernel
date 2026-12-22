// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;

import org.chromium.base.ContextUtils;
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

    public interface UriUploadCallback {
        void onUploadStarted(long uploadId, String error);
    }

    private long mNativeVeloRuntime;
    private final String mStorageDir;
    private final CopyOnWriteArrayList<EventListener> mListeners = new CopyOnWriteArrayList<>();
    private final AtomicInteger mNextRequestId = new AtomicInteger(1);
    private final Map<Long, File> mUriUploadSources = new HashMap<>();
    private static final ExecutorService URI_UPLOAD_EXECUTOR =
            Executors.newSingleThreadExecutor();
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());

    public VeloRuntime(String storageDir) {
        mStorageDir = storageDir;
        cleanupOldUriUploadSources();
        mNativeVeloRuntime =
                VeloRuntimeJni.get()
                        .create(
                                this,
                                VeloConfig.getAuthBaseUrl(),
                                VeloConfig.getSignalingUrl(),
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

    /** 更新昵称 / 头像；空字符串表示保持不变。 */
    public void updateProfile(String displayName, String avatarFileId) {
        VeloRuntimeJni.get()
                .updateProfile(
                        mNativeVeloRuntime,
                        displayName == null ? "" : displayName,
                        avatarFileId == null ? "" : avatarFileId);
    }

    /** 把已上传的日志文件登记为支持日志。 */
    public void submitSupportLog(
            String fileId, String appVersion, String platform, String note) {
        VeloRuntimeJni.get()
                .submitSupportLog(
                        mNativeVeloRuntime,
                        fileId == null ? "" : fileId,
                        appVersion == null ? "" : appVersion,
                        platform == null ? "" : platform,
                        note == null ? "" : note);
    }

    /** 把已上传的崩溃包登记为崩溃报告。 */
    public void submitSupportCrash(
            String fileId,
            String kind,
            String appVersion,
            String platform,
            String device,
            String processType,
            long crashTimeMs,
            String signature) {
        VeloRuntimeJni.get()
                .submitSupportCrash(
                        mNativeVeloRuntime,
                        fileId == null ? "" : fileId,
                        kind == null ? "" : kind,
                        appVersion == null ? "" : appVersion,
                        platform == null ? "" : platform,
                        device == null ? "" : device,
                        processType == null ? "" : processType,
                        crashTimeMs,
                        signature == null ? "" : signature);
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
    public void closeChannel(String channelId) {
        VeloRuntimeJni.get().closeChannel(mNativeVeloRuntime, channelId);
    }

    /** 用户主动上滑查看更早消息时调用。 */
    public void loadOlderMessages(String channelId) {
        VeloRuntimeJni.get().loadOlderMessages(mNativeVeloRuntime, channelId);
    }

    /** 创建频道；kind 为 text 或 voice。 */
    public void createChannel(String name, String kind) {
        VeloRuntimeJni.get().createChannel(mNativeVeloRuntime, name, kind);
    }

    private static final class PreparedUriUpload {
        File file;
        String displayName;
        String mime;
        long size;
        String error;
    }

    /**
     * 从 Android content:// URI 上传。文件会先复制到应用私有目录，再交给原生上传库。
     * 这是同步版本，适合调试；UI 建议使用带 callback 的异步版本。
     */
    public long startUploadUri(Uri uri) {
        PreparedUriUpload prepared = prepareUriUpload(uri);
        if (prepared.error != null) {
            VeloLog.w("Velo", "[velo.upload] prepare uri failed: " + prepared.error);
            return 0;
        }
        return startPreparedUpload(prepared);
    }

    /** 异步复制 content:// URI，复制完成后在主线程启动原生上传。 */
    public void startUploadUri(Uri uri, UriUploadCallback callback) {
        if (uri == null || mNativeVeloRuntime == 0) {
            if (callback != null) callback.onUploadStarted(0, "invalid_uri");
            return;
        }
        URI_UPLOAD_EXECUTOR.execute(
                () -> {
                    PreparedUriUpload prepared = prepareUriUpload(uri);
                    mMainHandler.post(
                            () -> {
                                if (prepared.error != null) {
                                    if (callback != null) {
                                        callback.onUploadStarted(0, prepared.error);
                                    }
                                    return;
                                }
                                long uploadId = startPreparedUpload(prepared);
                                if (callback != null) {
                                    callback.onUploadStarted(
                                            uploadId, uploadId == 0 ? "start_failed" : null);
                                }
                            });
                });
    }

    public long startUploadUri(String uri) {
        return startUploadUri(Uri.parse(uri));
    }

    public void startUploadUri(String uri, UriUploadCallback callback) {
        startUploadUri(Uri.parse(uri), callback);
    }

    private PreparedUriUpload prepareUriUpload(Uri uri) {
        PreparedUriUpload result = new PreparedUriUpload();
        if (uri == null || mNativeVeloRuntime == 0) {
            result.error = "invalid_uri";
            return result;
        }
        ContentResolver resolver = ContextUtils.getApplicationContext().getContentResolver();
        String displayName = null;
        long declaredSize = -1;
        try (Cursor cursor = resolver.query(
                uri,
                new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE},
                null,
                null,
                null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int nameIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                int sizeIndex = cursor.getColumnIndex(OpenableColumns.SIZE);
                if (nameIndex >= 0) displayName = cursor.getString(nameIndex);
                if (sizeIndex >= 0 && !cursor.isNull(sizeIndex)) {
                    declaredSize = cursor.getLong(sizeIndex);
                }
            }
        } catch (RuntimeException e) {
            VeloLog.w("Velo", "[velo.upload] cannot query content uri: " + e);
        }
        if (displayName == null || displayName.isEmpty()) {
            displayName = "upload-" + System.currentTimeMillis();
        }
        String mime = resolver.getType(uri);
        if (mime == null || mime.isEmpty()) mime = "application/octet-stream";

        File incomingDir = new File(mStorageDir, "upload_incoming");
        if (!incomingDir.exists() && !incomingDir.mkdirs()) {
            result.error = "create_directory_failed";
            return result;
        }
        File destination = new File(
                incomingDir, UUID.randomUUID() + "-" + sanitizeFileName(displayName));
        try (InputStream input = resolver.openInputStream(uri);
             FileOutputStream output = new FileOutputStream(destination)) {
            if (input == null) throw new IllegalStateException("openInputStream returned null");
            byte[] buffer = new byte[64 * 1024];
            int read;
            while ((read = input.read(buffer)) != -1) {
                output.write(buffer, 0, read);
            }
        } catch (Exception e) {
            destination.delete();
            VeloLog.w("Velo", "[velo.upload] content uri copy failed: " + e);
            result.error = "copy_failed";
            return result;
        }
        long actualSize = destination.length();
        if (declaredSize >= 0 && declaredSize != actualSize) {
            VeloLog.i("Velo", "[velo.upload] content uri size differs: "
                    + declaredSize + " -> " + actualSize);
        }
        if (actualSize <= 0) {
            destination.delete();
            result.error = "empty_file";
            return result;
        }
        result.file = destination;
        result.displayName = displayName;
        result.mime = mime;
        result.size = actualSize;
        return result;
    }

    private long startPreparedUpload(PreparedUriUpload prepared) {
        if (mNativeVeloRuntime == 0) {
            prepared.file.delete();
            return 0;
        }
        long uploadId = startUpload(
                prepared.file.getAbsolutePath(),
                prepared.displayName,
                prepared.mime,
                /* sha256= */ "",
                prepared.size);
        if (uploadId == 0) {
            prepared.file.delete();
            return 0;
        }
        mUriUploadSources.put(uploadId, prepared.file);
        return uploadId;
    }

    private static String sanitizeFileName(String name) {
        String sanitized = name.replaceAll("[\\\\/:*?\"<>|]", "_");
        if (sanitized.isEmpty()) sanitized = "upload.bin";
        return sanitized.length() > 180 ? sanitized.substring(sanitized.length() - 180) : sanitized;
    }

    private void cleanupOldUriUploadSources() {
        File incomingDir = new File(mStorageDir, "upload_incoming");
        File[] files = incomingDir.listFiles();
        if (files == null) return;
        long cutoff = System.currentTimeMillis() - 24 * 60 * 60 * 1000L;
        for (File file : files) {
            if (file.isFile() && file.lastModified() < cutoff && !file.delete()) {
                VeloLog.w("Velo", "[velo.upload] cannot delete stale source " + file);
            }
        }
    }

    private void cleanupUriUploadSource(String type, String payload) {
        if (!"upload.completed".equals(type) && !"upload.canceled".equals(type)) {
            return;
        }
        try {
            long uploadId = (long) new org.json.JSONObject(payload).optDouble("upload_id", -1);
            File source = mUriUploadSources.remove(uploadId);
            if (source != null && !source.delete() && source.exists()) {
                VeloLog.w("Velo", "[velo.upload] cannot delete source " + source);
            }
        } catch (Exception e) {
            VeloLog.w("Velo", "[velo.upload] bad upload cleanup payload: " + e);
        }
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

    public void retryUpload(long uploadId) {
        VeloRuntimeJni.get().retryUpload(mNativeVeloRuntime, uploadId);
    }

    public void cancelUpload(long uploadId) {
        VeloRuntimeJni.get().cancelUpload(mNativeVeloRuntime, uploadId);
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
        return startCachedDownload(fileId, "original");
    }

    /** 只提供 file_id + variant，由下载库选择对应表示并缓存。 */
    public long startCachedDownload(String fileId, String variant) {
        return VeloRuntimeJni.get()
                .startCachedDownload(
                        mNativeVeloRuntime,
                        fileId,
                        variant == null || variant.isEmpty() ? "original" : variant);
    }

    public void retryDownload(long downloadId) {
        VeloRuntimeJni.get().retryDownload(mNativeVeloRuntime, downloadId);
    }

    public void cancelDownload(long downloadId) {
        VeloRuntimeJni.get().cancelDownload(mNativeVeloRuntime, downloadId);
    }

    /** 取消缓存任务并删除本地下载缓存。 */
    public void clearDownloadCache() {
        VeloRuntimeJni.get().clearDownloadCache(mNativeVeloRuntime);
    }

    /** 删除当前频道中的一条消息。 */
    public void deleteMessage(String messageId) {
        VeloRuntimeJni.get().deleteMessage(mNativeVeloRuntime, messageId);
    }

    /** 调试/早期联调用：向当前文字频道发送文本。 */
    public void sendChatMessage(String body) {
        VeloRuntimeJni.get().sendChatMessage(mNativeVeloRuntime, body);
    }

    /** 发送已上传文件作为聊天附件。 */
    public void sendChatAttachment(
            String fileId, String kind, String name, String mime, long sizeBytes) {
        sendChatAttachment(fileId, kind, name, mime, sizeBytes, false);
    }

    /** 发送已上传文件作为聊天附件；sticker=true 时按图片表情渲染。 */
    public void sendChatAttachment(
            String fileId,
            String kind,
            String name,
            String mime,
            long sizeBytes,
            boolean sticker) {
        VeloRuntimeJni.get()
                .sendChatAttachment(
                        mNativeVeloRuntime,
                        fileId == null ? "" : fileId,
                        kind == null ? "file" : kind,
                        name == null ? "" : name,
                        mime == null ? "" : mime,
                        sizeBytes,
                        sticker);
    }

    /** 当前登录态，如 logged_out / restoring / logged_in。 */
    public String getAuthState() {
        if (mNativeVeloRuntime == 0) return "destroyed";
        return VeloRuntimeJni.get().getAuthState(mNativeVeloRuntime);
    }

    /** 内置表情包目录 JSON。 */
    public String getEmojiCatalogJson() {
        if (mNativeVeloRuntime == 0) return "{\"packs\":[]}";
        return VeloRuntimeJni.get().getEmojiCatalogJson(mNativeVeloRuntime);
    }

    /** 把消息 body 中的 [emoji:pack:id] token 替换为可显示文本。 */
    public String getEmojiDisplayText(String body) {
        if (mNativeVeloRuntime == 0 || body == null) return body == null ? "" : body;
        return VeloRuntimeJni.get()
                .getEmojiDisplayText(mNativeVeloRuntime, body);
    }

    /** 把表情项编码为消息 token。 */
    public String getEmojiToken(String packId, String itemId) {
        if (mNativeVeloRuntime == 0 || packId == null || itemId == null) return "";
        return VeloRuntimeJni.get()
                .getEmojiToken(mNativeVeloRuntime, packId, itemId);
    }

    /** 当前账号收藏表情 JSON。 */
    public String getStickersJson() {
        if (mNativeVeloRuntime == 0) return "{\"stickers\":[]}";
        return VeloRuntimeJni.get().getStickersJson(mNativeVeloRuntime);
    }

    public void addSticker(String fileId) {
        if (mNativeVeloRuntime == 0 || fileId == null) return;
        VeloRuntimeJni.get().addSticker(mNativeVeloRuntime, fileId);
    }

    public void removeSticker(String fileId) {
        if (mNativeVeloRuntime == 0 || fileId == null) return;
        VeloRuntimeJni.get().removeSticker(mNativeVeloRuntime, fileId);
    }

    // ---------------------------------------------------------------------
    // 语音房
    // ---------------------------------------------------------------------

    public void joinVoice(String channelId) {
        if (mNativeVeloRuntime == 0 || channelId == null) return;
        VeloRuntimeJni.get().joinVoice(mNativeVeloRuntime, channelId);
    }

    public void leaveVoice() {
        if (mNativeVeloRuntime == 0) return;
        VeloRuntimeJni.get().leaveVoice(mNativeVeloRuntime);
    }

    public void setVoiceMuted(boolean muted) {
        if (mNativeVeloRuntime == 0) return;
        VeloRuntimeJni.get().setVoiceMuted(mNativeVeloRuntime, muted);
    }

    public void setVoiceDeafened(boolean deafened) {
        if (mNativeVeloRuntime == 0) return;
        VeloRuntimeJni.get().setVoiceDeafened(mNativeVeloRuntime, deafened);
    }

    /** 平台音频被中断时暂停本地采集与远端播放，恢复后保留用户偏好。 */
    public void setVoiceAudioInterrupted(boolean interrupted) {
        if (mNativeVeloRuntime == 0) return;
        VeloRuntimeJni.get()
                .setVoiceAudioInterrupted(mNativeVeloRuntime, interrupted);
    }

    /** 0.0 ~ 1.0；按目标账号 user_id 保存，只在本机生效。 */
    public void setParticipantVolume(String userId, double volume) {
        if (mNativeVeloRuntime == 0 || userId == null) return;
        VeloRuntimeJni.get().setParticipantVolume(mNativeVeloRuntime, userId, volume);
    }

    public void serverMuteVoice(String targetUserId, boolean muted) {
        if (mNativeVeloRuntime == 0 || targetUserId == null) return;
        VeloRuntimeJni.get()
                .serverMuteVoice(mNativeVeloRuntime, targetUserId, muted);
    }

    /** 当前语音状态 JSON，供 Activity 重建后恢复 UI。 */
    public String getVoiceStateJson() {
        if (mNativeVeloRuntime == 0) return "{}";
        return VeloRuntimeJni.get().getVoiceStateJson(mNativeVeloRuntime);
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
        cleanupUriUploadSource(type, payload);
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

        void updateProfile(long handle, String displayName, String avatarFileId);

        void submitSupportLog(
                long handle,
                String fileId,
                String appVersion,
                String platform,
                String note);

        void submitSupportCrash(
                long handle,
                String fileId,
                String kind,
                String appVersion,
                String platform,
                String device,
                String processType,
                long crashTimeMs,
                String signature);

        void openChannel(long handle, String channelId);

        void closeChannel(long handle, String channelId);

        void loadOlderMessages(long handle, String channelId);

        void createChannel(long handle, String name, String kind);

        void sendChatMessage(long handle, String body);

        void sendChatAttachment(
                long handle,
                String fileId,
                String kind,
                String name,
                String mime,
                long sizeBytes,
                boolean sticker);

        void deleteMessage(long handle, String messageId);

        long startUpload(
                long handle,
                String filePath,
                String displayName,
                String mime,
                String sha256,
                long sizeBytes);

        void retryUpload(long handle, long uploadId);

        void cancelUpload(long handle, long uploadId);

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

        long startCachedDownload(long handle, String fileId, String variant);

        void retryDownload(long handle, long downloadId);

        void cancelDownload(long handle, long downloadId);

        void clearDownloadCache(long handle);

        String getAuthState(long handle);

        String getEmojiCatalogJson(long handle);

        String getEmojiDisplayText(long handle, String body);

        String getEmojiToken(long handle, String packId, String itemId);

        String getStickersJson(long handle);

        void addSticker(long handle, String fileId);

        void removeSticker(long handle, String fileId);

        void joinVoice(long handle, String channelId);

        void leaveVoice(long handle);

        void setVoiceMuted(long handle, boolean muted);

        void setVoiceDeafened(long handle, boolean deafened);

        void setVoiceAudioInterrupted(long handle, boolean interrupted);

        void setParticipantVolume(long handle, String userId, double volume);

        void serverMuteVoice(long handle, String targetUserId, boolean muted);

        String getVoiceStateJson(long handle);

        void destroy(long handle);
    }
}
