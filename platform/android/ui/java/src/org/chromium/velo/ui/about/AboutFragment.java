// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.about;

import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.widget.ProgressBar;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import org.chromium.velo.DeviceInfo;
import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloVersion;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** 关于 SKTalk。静态信息、项目主页和诊断日志上传。 */
public class AboutFragment extends BaseFragment {
    private static final String TAG = "Velo";
    private static final String PROJECT_URL =
            "https://github.com/SDU-xuzhimo/velo-kernel";
    private static final long DAY_MS = 24 * 60 * 60 * 1000L;
    private static final long MAX_LOG_FILE_BYTES = 2 * 1024 * 1024;
    private static final long MAX_LOG_TOTAL_BYTES = 8 * 1024 * 1024;
    private static final int MAX_LOG_FILES = 5;

    private final ExecutorService mExecutor = Executors.newSingleThreadExecutor();
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());

    private TextView mUploadLogs;
    private View mLogProgressRow;
    private ProgressBar mLogProgress;
    private TextView mLogStatus;

    private boolean mUploading;
    private long mPendingUploadId;
    private File mLogZip;

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_about;
    }

    @Override
    protected void initView(@NonNull View root) {
        setupPageHeader(root, "关于 SKTalk", null);

        root.findViewById(R.id.about_update_row)
                .setOnClickListener(v -> toast("暂时由管理员分发"));
        root.findViewById(R.id.about_project_row)
                .setOnClickListener(v -> openProjectPage());

        TextView version = root.findViewById(R.id.about_version);
        version.setText(getString(R.string.about_version, VeloVersion.get()));
        TextView updateVersion = root.findViewById(R.id.about_update_version);
        updateVersion.setText(VeloVersion.get());

        mUploadLogs = root.findViewById(R.id.about_upload_logs);
        mLogProgressRow = root.findViewById(R.id.about_log_progress_row);
        mLogProgress = root.findViewById(R.id.about_log_progress);
        mLogStatus = root.findViewById(R.id.about_log_status);
        mUploadLogs.setOnClickListener(v -> uploadLogs());
    }

    @Override
    public void onDestroy() {
        mExecutor.shutdownNow();
        deleteLogZip();
        super.onDestroy();
    }

    private void openProjectPage() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(PROJECT_URL)));
        } catch (ActivityNotFoundException e) {
            toast("没有可以打开链接的应用");
        }
    }

    private void uploadLogs() {
        if (mUploading || !isAdded()) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            showMessage("正在启动，请稍候");
            return;
        }
        mUploading = true;
        mPendingUploadId = 0;
        mUploadLogs.setEnabled(false);
        mUploadLogs.setAlpha(0.5f);
        showBusy("正在整理诊断日志…");

        File cacheDir = requireContext().getCacheDir();
        File logDir =
                new File(
                        requireContext().getDataDir(),
                        "app_velo/velo/diagnostics/logs");
        long cutoff = System.currentTimeMillis() - DAY_MS;
        mExecutor.execute(
                () -> {
                    File zip = buildLogArchive(cacheDir, logDir, cutoff);
                    mMainHandler.post(
                            () -> {
                                if (!isAdded()) {
                                    if (zip != null) {
                                        zip.delete();
                                    }
                                    return;
                                }
                                if (zip == null) {
                                    finishWithError("日志打包失败，请重试");
                                    return;
                                }
                                mLogZip = zip;
                                long uploadId =
                                        runtime.startUpload(
                                                zip.getAbsolutePath(),
                                                zip.getName(),
                                                "application/zip",
                                                /* sha256= */ "",
                                                zip.length());
                                if (uploadId <= 0) {
                                    finishWithError("日志上传失败，请重试");
                                    return;
                                }
                                mPendingUploadId = uploadId;
                                showBusy("正在上传日志…");
                            });
                });
    }

    private File buildLogArchive(File cacheDir, File logDir, long cutoff) {
        File zip =
                new File(
                        cacheDir,
                        "sktalk-logs-" + System.currentTimeMillis() + ".zip");
        List<File> logs = new ArrayList<>();
        File[] files = logDir.listFiles();
        if (files != null) {
            Arrays.sort(files, Comparator.comparingLong(File::lastModified).reversed());
            for (File file : files) {
                if (file.isFile()
                        && file.getName().endsWith(".log")
                        && file.lastModified() >= cutoff) {
                    logs.add(file);
                    if (logs.size() >= MAX_LOG_FILES) {
                        break;
                    }
                }
            }
        }

        try (ZipOutputStream output =
                new ZipOutputStream(new FileOutputStream(zip))) {
            output.putNextEntry(new ZipEntry("device.txt"));
            output.write(buildDeviceInfo().getBytes(StandardCharsets.UTF_8));
            output.closeEntry();

            StringBuilder combined = new StringBuilder();
            long total = 0;
            for (File log : logs) {
                if (total >= MAX_LOG_TOTAL_BYTES) {
                    break;
                }
                long budget = Math.min(MAX_LOG_FILE_BYTES, MAX_LOG_TOTAL_BYTES - total);
                byte[] data = readTail(log, budget);
                if (data.length == 0) {
                    continue;
                }
                String text = redact(new String(data, StandardCharsets.UTF_8));
                combined.append(text);
                if (!text.endsWith("\n")) {
                    combined.append('\n');
                }
                total += text.getBytes(StandardCharsets.UTF_8).length;
            }

            // 所有日志内容直接拼接进一个文件，不添加分段标题。
            output.putNextEntry(new ZipEntry("sktalk-logs.txt"));
            output.write(combined.toString().getBytes(StandardCharsets.UTF_8));
            output.closeEntry();
            return zip;
        } catch (Exception e) {
            VeloLog.w(TAG, "[velo.support] build log archive failed: " + e);
            zip.delete();
            return null;
        }
    }

    private String buildDeviceInfo() {
        String username = "";
        String payload = app().getLastAuthUserJson();
        if (payload != null && !payload.isEmpty()) {
            try {
                username = new JSONObject(payload).optString("username", "");
            } catch (JSONException ignored) {
            }
        }
        String versionName = "";
        try {
            versionName =
                    requireContext()
                            .getPackageManager()
                            .getPackageInfo(requireContext().getPackageName(), 0)
                            .versionName;
        } catch (Exception ignored) {
        }
        return "SKTalk support log\n"
                + "app_version="
                + VeloVersion.get()
                + "\n"
                + "package_version="
                + versionName
                + "\n"
                + "package="
                + requireContext().getPackageName()
                + "\n"
                + "device="
                + Build.MANUFACTURER
                + " "
                + Build.MODEL
                + "\n"
                + "android="
                + Build.VERSION.RELEASE
                + " (SDK "
                + Build.VERSION.SDK_INT
                + ")\n"
                + "platform="
                + DeviceInfo.getPlatform()
                + "\n"
                + "username="
                + username
                + "\n"
                + "created_at="
                + new SimpleDateFormat("yyyy-MM-dd HH:mm:ss Z", Locale.US)
                        .format(new Date())
                + "\n";
    }

    private static byte[] readTail(File file, long maxBytes) throws Exception {
        long length = file.length();
        long start = Math.max(0, length - maxBytes);
        int size = (int) Math.min(maxBytes, length - start);
        byte[] data = new byte[size];
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            input.seek(start);
            input.readFully(data);
        }
        return data;
    }

    private static String redact(String text) {
        String result =
                text.replaceAll(
                        "(?i)(authorization:\\s*bearer\\s+)\\S+",
                        "$1[redacted]");
        result =
                result.replaceAll(
                        "(?i)(session_token|password|token)(\\s*[=:]\\s*)[^\\s,;\\\"}]+",
                        "$1$2[redacted]");
        return result;
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if (handleSessionEndEvent(type, payload)) {
            return;
        }
        switch (type) {
            case "upload.progress":
                handleUploadProgress(payload);
                break;
            case "upload.completed":
                handleUploadCompleted(payload);
                break;
            case "upload.failed":
                if (isPendingUpload(payload)) {
                    finishWithError("日志上传失败，请重试");
                }
                break;
            case "support.log.uploaded":
                finishWithSuccess("日志已上传，感谢反馈");
                break;
            case "support.log.error":
                finishWithError("日志登记失败，请重试");
                break;
            default:
                break;
        }
    }

    private void handleUploadProgress(@Nullable String payload) {
        if (!isPendingUpload(payload)) {
            return;
        }
        try {
            JSONObject progress = new JSONObject(payload);
            int percent =
                    (int) Math.round(progress.optDouble("overall_progress", 0) * 100);
            showBusy("正在上传日志… " + percent + "%");
        } catch (JSONException ignored) {
        }
    }

    private void handleUploadCompleted(@Nullable String payload) {
        if (!isPendingUpload(payload)) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            JSONObject file = root.optJSONObject("file");
            String fileId = file == null ? "" : file.optString("id", "");
            if (fileId.isEmpty()) {
                finishWithError("日志上传失败，请重试");
                return;
            }
            VeloRuntime runtime = runtime();
            if (runtime == null) {
                finishWithError("登录状态已失效");
                return;
            }
            showBusy("正在登记日志…");
            runtime.submitSupportLog(
                    fileId, VeloVersion.get(), DeviceInfo.getPlatform(), "");
        } catch (JSONException e) {
            finishWithError("日志上传失败，请重试");
        }
    }

    private boolean isPendingUpload(@Nullable String payload) {
        if (mPendingUploadId <= 0 || payload == null) {
            return false;
        }
        try {
            return (long) new JSONObject(payload).optDouble("upload_id", 0)
                    == mPendingUploadId;
        } catch (JSONException e) {
            return false;
        }
    }

    private void showBusy(String text) {
        if (mLogProgressRow != null) {
            mLogProgressRow.setVisibility(View.VISIBLE);
        }
        if (mLogProgress != null) {
            mLogProgress.setVisibility(View.VISIBLE);
        }
        showMessage(text);
    }

    private void showMessage(String text) {
        if (mLogStatus != null) {
            mLogStatus.setText(text);
            mLogStatus.setVisibility(View.VISIBLE);
        }
    }

    private void finishWithSuccess(String text) {
        finish(text, true);
    }

    private void finishWithError(String text) {
        finish(text, false);
    }

    private void finish(String text, boolean success) {
        mUploading = false;
        mPendingUploadId = 0;
        if (mUploadLogs != null) {
            mUploadLogs.setEnabled(true);
            mUploadLogs.setAlpha(1f);
        }
        if (mLogProgress != null) {
            mLogProgress.setVisibility(View.GONE);
        }
        if (mLogProgressRow != null) {
            mLogProgressRow.setVisibility(View.VISIBLE);
        }
        showMessage(text);
        deleteLogZip();
        if (success) {
            toast(text);
        }
    }

    private void deleteLogZip() {
        if (mLogZip != null) {
            mLogZip.delete();
            mLogZip = null;
        }
    }
}
