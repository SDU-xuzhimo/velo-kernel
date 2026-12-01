// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.account;

import android.app.AlertDialog;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import org.chromium.velo.R;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** 存储空间页：统计本机数据占用，并支持清理下载缓存。 */
public class StorageFragment extends BaseFragment {
    private final ExecutorService mExecutor = Executors.newSingleThreadExecutor();
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());

    private TextView mTotal;
    private ProgressBar mProgress;
    private TextView mDownloadSize;
    private TextView mMessageSize;
    private TextView mOtherSize;
    private LinearLayout mCategories;
    private TextView mClearHint;
    private View mClear;

    private long mDownloadBytes;
    private boolean mClearing;
    private boolean mComputing;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_storage;
    }

    @Override
    protected void initView(@NonNull View root) {
        setupPageHeader(root, "存储空间", "管理 SKTalk 在本机占用的空间");
        mTotal = root.findViewById(R.id.storage_total);
        mProgress = root.findViewById(R.id.storage_progress);
        mDownloadSize = root.findViewById(R.id.storage_download_size);
        mMessageSize = root.findViewById(R.id.storage_message_size);
        mOtherSize = root.findViewById(R.id.storage_other_size);
        mCategories = root.findViewById(R.id.storage_categories);
        mClearHint = root.findViewById(R.id.storage_clear_hint);
        mClear = root.findViewById(R.id.storage_clear);
        mClear.setOnClickListener(v -> confirmClearCache());
        computeStorage();
    }

    @Override
    public void onStart() {
        super.onStart();
        computeStorage();
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if (handleSessionEndEvent(type, payload)) {
            return;
        }
        if ("download.cache.cleared".equals(type)) {
            mClearing = false;
            boolean deleted = true;
            try {
                deleted = payload == null || new JSONObject(payload).optBoolean("deleted", true);
            } catch (JSONException ignored) {
            }
            toast(deleted ? "下载缓存已清理" : "部分缓存未能清理");
            computeStorage();
        }
    }

    @Override
    public void onDestroy() {
        mExecutor.shutdownNow();
        super.onDestroy();
    }

    private void computeStorage() {
        if (mComputing || !isAdded()) {
            return;
        }
        mComputing = true;
        Context context = requireContext().getApplicationContext();
        File dataDir = context.getDataDir();
        File filesDir = context.getFilesDir();
        mExecutor.execute(
                () -> {
                    long total = sizeOf(dataDir);
                    long download = sizeOf(new File(filesDir, "download_cache"));
                    long upload = sizeOf(new File(filesDir, "upload_incoming"));
                    long messages = sizeOfMatching(filesDir, "velo_messages.sqlite");
                    long transfer =
                            sizeOfMatching(filesDir, "velo_uploads.sqlite")
                                    + sizeOfMatching(filesDir, "velo_downloads.sqlite");
                    long known = download + upload + messages + transfer;
                    long other = Math.max(0, total - known);
                    mMainHandler.post(
                            () -> {
                                mComputing = false;
                                if (!isAdded()) {
                                    return;
                                }
                                applyStats(
                                        total,
                                        download,
                                        upload,
                                        messages,
                                        transfer,
                                        other);
                            });
                });
    }

    private void applyStats(
            long total,
            long download,
            long upload,
            long messages,
            long transfer,
            long other) {
        mDownloadBytes = download;

        mTotal.setText(formatSize(total));
        mDownloadSize.setText(formatSize(download));
        mMessageSize.setText(formatSize(messages));
        mOtherSize.setText(formatSize(other));
        mClearHint.setText(download > 0 ? "释放 " + formatSize(download) : "无缓存");
        mProgress.setProgress(total <= 0 ? 0 : (int) Math.min(100, (download + messages) * 100 / total));
        mClear.setAlpha(mClearing ? 0.5f : 1f);

        mCategories.removeAllViews();
        addCategory(
                R.drawable.ic_image,
                "下载缓存",
                "图片、视频和文件的本地缓存",
                download);
        addDivider();
        addCategory(
                R.drawable.ic_upload,
                "上传临时文件",
                "尚未完成的上传源文件",
                upload);
        addDivider();
        addCategory(
                R.drawable.ic_file,
                "消息数据",
                "频道、消息与同步状态",
                messages);
        addDivider();
        addCategory(
                R.drawable.ic_storage,
                "传输队列",
                "上传和下载任务记录",
                transfer);
        addDivider();
        addCategory(
                R.drawable.ic_info,
                "其他应用数据",
                "Chromium 运行数据和其他文件",
                other);
    }

    private void addCategory(int iconRes, String title, String subtitle, long bytes) {
        View row =
                LayoutInflater.from(requireContext())
                        .inflate(R.layout.item_storage_category, mCategories, false);
        ImageView icon = row.findViewById(R.id.storage_category_icon);
        TextView titleView = row.findViewById(R.id.storage_category_title);
        TextView subtitleView = row.findViewById(R.id.storage_category_subtitle);
        TextView sizeView = row.findViewById(R.id.storage_category_size);
        icon.setImageResource(iconRes);
        titleView.setText(title);
        subtitleView.setText(subtitle);
        sizeView.setText(formatSize(bytes));
        mCategories.addView(row);
    }

    private void addDivider() {
        View divider = new View(requireContext());
        divider.setBackgroundColor(requireContext().getColor(R.color.sk_line));
        LinearLayout.LayoutParams params =
                new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT,
                        (int) (getResources().getDisplayMetrics().density + 0.5f));
        params.leftMargin = dp(64);
        divider.setLayoutParams(params);
        mCategories.addView(divider);
    }

    private void confirmClearCache() {
        if (mClearing) {
            return;
        }
        if (mDownloadBytes <= 0) {
            toast("没有可清理的下载缓存");
            return;
        }
        new AlertDialog.Builder(requireContext())
                .setTitle("清理下载缓存")
                .setMessage(
                        "将删除 "
                                + formatSize(mDownloadBytes)
                                + " 的图片和文件缓存。消息记录不会丢失，已下载内容会在再次打开时重新下载。")
                .setPositiveButton(
                        "清理",
                        (dialog, which) -> clearCache())
                .setNegativeButton("取消", null)
                .show();
    }

    private void clearCache() {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            toast("正在启动，请稍候");
            return;
        }
        mClearing = true;
        mClearHint.setText("正在清理…");
        mClear.setAlpha(0.5f);
        runtime.clearDownloadCache();
    }

    private static long sizeOfMatching(File dir, String prefix) {
        long total = 0;
        File[] files = dir.listFiles();
        if (files == null) {
            return 0;
        }
        for (File file : files) {
            if (file.isFile() && file.getName().startsWith(prefix)) {
                total += file.length();
            }
        }
        return total;
    }

    private static long sizeOf(@Nullable File file) {
        if (file == null || !file.exists()) {
            return 0;
        }
        if (file.isFile()) {
            return file.length();
        }
        File[] children = file.listFiles();
        if (children == null) {
            return 0;
        }
        long total = 0;
        for (File child : children) {
            total += sizeOf(child);
        }
        return total;
    }

    private static String formatSize(long bytes) {
        if (bytes <= 0) {
            return "0 B";
        }
        if (bytes < 1024) {
            return bytes + " B";
        }
        if (bytes < 1024 * 1024) {
            return String.format(Locale.US, "%.1f KB", bytes / 1024f);
        }
        if (bytes < 1024L * 1024 * 1024) {
            return String.format(Locale.US, "%.1f MB", bytes / (1024f * 1024f));
        }
        return String.format(Locale.US, "%.2f GB", bytes / (1024f * 1024f * 1024f));
    }

    private int dp(int value) {
        return (int) (getResources().getDisplayMetrics().density * value + 0.5f);
    }
}
