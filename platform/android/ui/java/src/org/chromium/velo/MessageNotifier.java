// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.os.Build;

import org.chromium.velo.ui.NewPageActivity;

import org.json.JSONObject;

/**
 * 文本频道的本地通知。
 *
 * <p>只在 App 进程存活、WebSocket 能收到 {@code chat.channel.activity} 时工作。
 * App 被杀后的离线通知需要推送通道，另行接入。
 */
public final class MessageNotifier {
    private static final String TAG = "Velo";
    private static final String CHANNEL_ID = "messages";
    private static final String GROUP_KEY = "velo_messages";
    private static final int BASE_ID = 1000;

    private MessageNotifier() {}

    public static void initialize(Context context) {
        if (context == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.O) {
            return;
        }
        NotificationManager manager =
                (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
        if (manager == null) {
            return;
        }
        NotificationChannel channel =
                new NotificationChannel(
                        CHANNEL_ID, "消息", NotificationManager.IMPORTANCE_HIGH);
        channel.setDescription("频道新消息提醒");
        channel.enableVibration(true);
        manager.createNotificationChannel(channel);
    }

    public static void onEvent(
            Context context, String type, String payload, boolean foreground) {
        if (context == null || type == null || payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject data = new JSONObject(payload);
            if ("chat.channel.activity".equals(type)) {
                if (foreground || !data.optBoolean("should_notify", false)) {
                    return;
                }
                post(context, data);
            } else if ("chat.channel.read".equals(type)) {
                cancel(context, data.optString("channel_id", ""));
            } else if ("chat.channel.opened".equals(type)) {
                JSONObject channel = data.optJSONObject("channel");
                if (channel != null) {
                    cancel(context, channel.optString("id", ""));
                }
            }
        } catch (Exception e) {
            VeloLog.w(TAG, "[velo.notify] bad payload: " + type);
        }
    }

    public static void cancel(Context context, String channelId) {
        if (context == null || channelId == null || channelId.isEmpty()) {
            return;
        }
        NotificationManager manager =
                (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
        if (manager != null) {
            manager.cancel(channelId, notificationId(channelId));
        }
    }

    private static void post(Context context, JSONObject data) {
        String channelId = data.optString("channel_id", "");
        if (channelId.isEmpty()) {
            return;
        }
        String channelName = data.optString("channel_name", "");
        if (channelName.isEmpty()) {
            channelName = "频道";
        }
        String sender = data.optString("sender_name", "");
        String preview = data.optString("preview", "");
        int unread = Math.max(1, data.optInt("unread_count", 1));
        String text;
        if (preview.isEmpty()) {
            text = sender.isEmpty() ? "你有一条新消息" : sender + "：新消息";
        } else {
            text = sender.isEmpty() ? preview : sender + "：" + preview;
        }

        Intent intent = new Intent(context, NewPageActivity.class);
        intent.putExtra("velo_text_channel_id", channelId);
        intent.putExtra("velo_text_channel_name", channelName);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);

        int requestCode = notificationId(channelId);
        PendingIntent pendingIntent =
                PendingIntent.getActivity(
                        context,
                        requestCode,
                        intent,
                        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);

        Notification.Builder builder =
                Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
                        ? new Notification.Builder(context, CHANNEL_ID)
                        : new Notification.Builder(context);
        builder.setSmallIcon(R.drawable.ic_notification)
                .setContentTitle(channelName)
                .setContentText(text)
                .setNumber(unread)
                .setWhen(System.currentTimeMillis())
                .setShowWhen(true)
                .setAutoCancel(true)
                .setOnlyAlertOnce(false)
                .setCategory(Notification.CATEGORY_MESSAGE)
                .setPriority(Notification.PRIORITY_HIGH)
                .setGroup(GROUP_KEY)
                .setContentIntent(pendingIntent);

        NotificationManager manager =
                (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
        if (manager == null) {
            return;
        }
        try {
            manager.notify(channelId, notificationId(channelId), builder.build());
        } catch (SecurityException e) {
            // Android 13+ 未授予通知权限；静默失败，频道列表仍有未读 badge。
            VeloLog.w(TAG, "[velo.notify] notification permission denied");
        }
    }

    private static int notificationId(String channelId) {
        return BASE_ID + (channelId.hashCode() & 0x7fffffff) % 100000;
    }
}
