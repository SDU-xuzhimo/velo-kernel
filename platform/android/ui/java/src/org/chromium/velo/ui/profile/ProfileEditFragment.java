// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo.ui.profile;

import android.content.ContentResolver;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.View;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.graphics.drawable.RoundedBitmapDrawable;
import androidx.core.graphics.drawable.RoundedBitmapDrawableFactory;

import org.chromium.velo.R;
import org.chromium.velo.VeloLog;
import org.chromium.velo.VeloRuntime;
import org.chromium.velo.ui.BaseFragment;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.InputStream;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** 编辑资料：上传头像、修改昵称。 */
public class ProfileEditFragment extends BaseFragment {
    private static final String TAG = "Velo";

    private final ExecutorService mImageExecutor = Executors.newSingleThreadExecutor();
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());

    private ActivityResultLauncher<String[]> mImagePicker;

    private ImageView mAvatarImage;
    private TextView mAvatarInitial;
    private EditText mNickname;
    private TextView mNicknameCount;
    private TextView mAccount;
    private TextView mSave;
    private TextView mStatus;
    private TextView mError;

    private String mUsername = "";
    private String mAvatarFileId = "";
    private String mLoadedAvatarFileId = "";
    private Uri mSelectedAvatarUri;
    private String mUploadedAvatarFileId = "";
    private long mPendingUploadId;
    private boolean mSaving;
    private boolean mNameInitialized;

    @Override
    public void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        mImagePicker =
                registerForActivityResult(
                        new ActivityResultContracts.OpenDocument(),
                        uri -> {
                            if (uri != null) {
                                onAvatarPicked(uri);
                            }
                        });
    }

    @Override
    protected int getLayoutId() {
        return R.layout.fragment_profile_edit;
    }

    @Override
    protected void initView(@NonNull View root) {
        setupPageHeader(root, "编辑资料", "设置你的头像和昵称");
        mAvatarImage = root.findViewById(R.id.edit_avatar_image);
        mAvatarInitial = root.findViewById(R.id.edit_avatar_initial);
        mNickname = root.findViewById(R.id.edit_nickname);
        mNicknameCount = root.findViewById(R.id.edit_nickname_count);
        mAccount = root.findViewById(R.id.edit_account);
        mSave = root.findViewById(R.id.edit_save);
        mStatus = root.findViewById(R.id.edit_status);
        mError = root.findViewById(R.id.edit_error);

        root.findViewById(R.id.edit_avatar_container)
                .setOnClickListener(v -> pickAvatar());
        mSave.setOnClickListener(v -> save());
        mNickname.addTextChangedListener(
                new TextWatcher() {
                    @Override
                    public void beforeTextChanged(
                            CharSequence s, int start, int count, int after) {}

                    @Override
                    public void onTextChanged(CharSequence s, int start, int before, int count) {}

                    @Override
                    public void afterTextChanged(Editable s) {
                        mNicknameCount.setText(
                                Math.min(32, s == null ? 0 : s.length()) + "/32");
                    }
                });
        mNickname.setOnEditorActionListener(
                (v, actionId, event) -> {
                    save();
                    return true;
                });

        applyUser(app().getLastAuthUserJson());
        setBusy(false);
    }

    @Override
    public void onStart() {
        super.onStart();
        applyUser(app().getLastAuthUserJson());
        loadAvatar(mAvatarFileId);
    }

    @Override
    public void onDestroy() {
        mImageExecutor.shutdownNow();
        super.onDestroy();
    }

    private void pickAvatar() {
        if (mSaving) {
            return;
        }
        try {
            mImagePicker.launch(new String[] {"image/*"});
        } catch (RuntimeException e) {
            showError("无法打开图片选择器");
        }
    }

    private void onAvatarPicked(Uri uri) {
        mSelectedAvatarUri = uri;
        mUploadedAvatarFileId = "";
        try {
            requireContext()
                    .getContentResolver()
                    .takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            VeloLog.w(TAG, "[velo.ui] avatar uri is not persistable");
        }
        loadLocalAvatar(uri);
        hideError();
    }

    private void save() {
        if (mSaving) {
            return;
        }
        String nickname = mNickname.getText().toString().trim();
        if (nickname.isEmpty()) {
            showError("昵称不能为空");
            return;
        }
        if (nickname.length() > 32) {
            showError("昵称最多 32 个字符");
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            showError("正在启动，请稍候");
            return;
        }
        hideError();
        setBusy(true);
        if (mSelectedAvatarUri != null) {
            if (!mUploadedAvatarFileId.isEmpty()) {
                updateProfile(mUploadedAvatarFileId);
                return;
            }
            showStatus("正在上传头像…");
            mPendingUploadId = 0;
            runtime.startUploadUri(
                    mSelectedAvatarUri,
                    (uploadId, error) -> {
                        if (error != null || uploadId <= 0) {
                            setBusy(false);
                            showError("头像上传失败");
                            return;
                        }
                        mPendingUploadId = uploadId;
                    });
        } else {
            updateProfile("");
        }
    }

    private void updateProfile(String avatarFileId) {
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            setBusy(false);
            showError("正在启动，请稍候");
            return;
        }
        showStatus("正在保存…");
        runtime.updateProfile(mNickname.getText().toString().trim(), avatarFileId);
    }

    private void applyUser(@Nullable String payload) {
        if (payload == null || payload.isEmpty()) {
            return;
        }
        try {
            JSONObject user = new JSONObject(payload);
            mUsername = user.optString("username", "");
            String displayName = user.optString("display_name", "");
            if (displayName.isEmpty()) {
                displayName = mUsername;
            }
            String avatarFileId = user.optString("avatar_file_id", "");
            boolean avatarChanged = !avatarFileId.equals(mAvatarFileId);
            mAvatarFileId = avatarFileId;

            if (!mNameInitialized) {
                mNickname.setText(displayName);
                mNickname.setSelection(mNickname.getText().length());
                mNameInitialized = true;
            }
            if (mAvatarInitial.getVisibility() != View.GONE
                    && TextUtils.isEmpty(avatarFileId)) {
                mAvatarInitial.setText(initialOf(displayName));
            }
            mAccount.setText(mUsername.isEmpty() ? "" : "@" + mUsername);

            if (avatarChanged && mSelectedAvatarUri == null) {
                if (avatarFileId.isEmpty()) {
                    showInitialAvatar(displayName);
                } else {
                    loadAvatar(avatarFileId);
                }
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad auth.user payload");
        }
    }

    private void loadAvatar(String fileId) {
        if (TextUtils.isEmpty(fileId)
                || fileId.equals(mLoadedAvatarFileId)
                || mSelectedAvatarUri != null) {
            return;
        }
        VeloRuntime runtime = runtime();
        if (runtime == null) {
            runWhenRuntimeReady(() -> loadAvatar(fileId));
            return;
        }
        mLoadedAvatarFileId = fileId;
        runtime.startCachedDownload(fileId, "avatar");
    }

    private void loadLocalAvatar(Uri uri) {
        ContentResolver resolver = requireContext().getContentResolver();
        mImageExecutor.execute(
                () -> {
                    Bitmap bitmap = decodeSampled(resolver, uri, 512);
                    mMainHandler.post(
                            () -> {
                                if (bitmap != null && isAdded()) {
                                    setAvatarBitmap(bitmap);
                                }
                            });
                });
    }

    private void loadAvatarFile(String path) {
        mImageExecutor.execute(
                () -> {
                    Bitmap bitmap = decodeSampled(path, 512);
                    mMainHandler.post(
                            () -> {
                                if (bitmap != null && isAdded()) {
                                    setAvatarBitmap(bitmap);
                                }
                            });
                });
    }

    private void setAvatarBitmap(Bitmap bitmap) {
        RoundedBitmapDrawable drawable =
                RoundedBitmapDrawableFactory.create(getResources(), bitmap);
        drawable.setCircular(true);
        mAvatarImage.setImageDrawable(drawable);
        mAvatarInitial.setVisibility(View.GONE);
    }

    private void showInitialAvatar(String displayName) {
        mAvatarImage.setImageDrawable(null);
        mAvatarInitial.setText(initialOf(displayName));
        mAvatarInitial.setVisibility(View.VISIBLE);
    }

    @Override
    protected void onAppEvent(String type, String payload) {
        if (handleSessionEndEvent(type, payload)) {
            return;
        }
        switch (type) {
            case "auth.user":
                applyUser(payload);
                break;
            case "upload.progress":
                handleUploadProgress(payload);
                break;
            case "upload.completed":
                handleUploadCompleted(payload);
                break;
            case "upload.failed":
                if (isPendingUpload(payload)) {
                    setBusy(false);
                    showError("头像上传失败，请重试");
                }
                break;
            case "auth.profile.updated":
                setBusy(false);
                toast("资料已更新");
                requireActivity().finish();
                break;
            case "auth.profile.error":
                setBusy(false);
                showError(profileErrorMessage(payload));
                break;
            case "download.completed":
                handleDownloadCompleted(payload);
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
            showStatus("正在上传头像… " + percent + "%");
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
                setBusy(false);
                showError("头像上传失败");
                return;
            }
            mUploadedAvatarFileId = fileId;
            updateProfile(fileId);
        } catch (JSONException e) {
            setBusy(false);
            showError("头像上传失败");
        }
    }

    private void handleDownloadCompleted(@Nullable String payload) {
        if (payload == null) {
            return;
        }
        try {
            JSONObject root = new JSONObject(payload);
            JSONObject file = root.optJSONObject("file");
            if (file == null || !"avatar".equals(file.optString("variant", ""))) {
                return;
            }
            String fileId = file.optString("id", "");
            if (!fileId.equals(mAvatarFileId)) {
                return;
            }
            String path = file.optString("local_path", "");
            if (!path.isEmpty()) {
                loadAvatarFile(path);
            }
        } catch (JSONException e) {
            VeloLog.w(TAG, "[velo.ui] bad download.completed payload");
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

    private void setBusy(boolean busy) {
        mSaving = busy;
        mSave.setEnabled(!busy);
        mSave.setAlpha(busy ? 0.55f : 1f);
        mNickname.setEnabled(!busy);
        if (!busy) {
            mStatus.setVisibility(View.GONE);
        }
    }

    private void showStatus(String text) {
        mStatus.setText(text);
        mStatus.setVisibility(View.VISIBLE);
    }

    private void showError(String text) {
        mError.setText(text);
        mError.setVisibility(View.VISIBLE);
    }

    private void hideError() {
        mError.setVisibility(View.GONE);
    }

    private String profileErrorMessage(@Nullable String payload) {
        String code = "";
        if (payload != null) {
            try {
                code = new JSONObject(payload).optString("code", "");
            } catch (JSONException ignored) {
            }
        }
        switch (code) {
            case "network_error":
                return "网络请求失败，请检查网络";
            case "file_not_found":
                return "头像文件不存在，请重新选择";
            case "avatar variant is unavailable":
                return "图片处理失败，请换一张图片";
            case "not_logged_in":
                return "登录状态已失效，请重新登录";
            default:
                return "资料保存失败，请重试";
        }
    }

    private static String initialOf(String name) {
        if (name == null || name.trim().isEmpty()) {
            return "U";
        }
        return name.trim().substring(0, 1).toUpperCase(Locale.ROOT);
    }

    private static Bitmap decodeSampled(ContentResolver resolver, Uri uri, int maxSize) {
        try {
            BitmapFactory.Options bounds = new BitmapFactory.Options();
            bounds.inJustDecodeBounds = true;
            try (InputStream input = resolver.openInputStream(uri)) {
                if (input == null) {
                    return null;
                }
                BitmapFactory.decodeStream(input, null, bounds);
            }
            if (bounds.outWidth <= 0 || bounds.outHeight <= 0) {
                return null;
            }
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inSampleSize = sampleSize(bounds.outWidth, bounds.outHeight, maxSize);
            try (InputStream input = resolver.openInputStream(uri)) {
                if (input == null) {
                    return null;
                }
                return BitmapFactory.decodeStream(input, null, options);
            }
        } catch (Exception e) {
            return null;
        }
    }

    private static Bitmap decodeSampled(String path, int maxSize) {
        BitmapFactory.Options bounds = new BitmapFactory.Options();
        bounds.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(path, bounds);
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) {
            return null;
        }
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inSampleSize = sampleSize(bounds.outWidth, bounds.outHeight, maxSize);
        return BitmapFactory.decodeFile(path, options);
    }

    private static int sampleSize(int width, int height, int maxSize) {
        int sample = 1;
        while (width / (sample * 2) >= maxSize || height / (sample * 2) >= maxSize) {
            sample *= 2;
        }
        return sample;
    }
}
