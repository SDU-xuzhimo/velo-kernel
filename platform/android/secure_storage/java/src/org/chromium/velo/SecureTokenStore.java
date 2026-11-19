// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

package org.chromium.velo;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

import org.chromium.base.ContextUtils;
import org.chromium.base.Log;

import org.jni_zero.CalledByNative;
import org.jni_zero.JNINamespace;

/**
 * Android Keystore + AES/GCM 加密的会话凭证存储。
 *
 * <p>只在 app 私有目录保存密文；密钥由 Keystore 生成且不可导出。明文 JSON 只存在于内存中，
 * 不写日志。Keystore 密钥失效时清除凭证并要求重新登录。
 */
@JNINamespace("velo")
public final class SecureTokenStore {
    private static final String TAG = "VeloSecureStore";
    private static final String ANDROID_KEYSTORE = "AndroidKeyStore";
    private static final String KEY_ALIAS = "velo_session_key";
    private static final String FILE_NAME = "session.bin";
    private static final byte VERSION = 1;
    private static final int TAG_BITS = 128;

    private SecureTokenStore() {}

    @CalledByNative
    public static boolean save(String plaintext) {
        if (plaintext == null) {
            return false;
        }
        File target = getFile();
        File temp = new File(target.getPath() + ".tmp");
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            // Keystore 默认要求由系统生成 IV；不要传 GCMParameterSpec。
            cipher.init(Cipher.ENCRYPT_MODE, getOrCreateKey());
            byte[] iv = cipher.getIV();
            if (iv == null || iv.length == 0 || iv.length > 32) {
                throw new IllegalStateException("missing IV");
            }
            byte[] ciphertext = cipher.doFinal(plaintext.getBytes(StandardCharsets.UTF_8));

            try (FileOutputStream out = new FileOutputStream(temp)) {
                out.write(VERSION);
                out.write(iv.length);
                out.write(iv);
                out.write(ciphertext);
                out.getFD().sync();
            }

            if (!temp.renameTo(target)) {
                if (!target.delete() || !temp.renameTo(target)) {
                    temp.delete();
                    return false;
                }
            }
            return true;
        } catch (Exception e) {
            Log.w(TAG, "save failed: %s", e.getClass().getSimpleName());
            temp.delete();
            return false;
        }
    }

    @CalledByNative
    public static String load() {
        File file = getFile();
        if (!file.exists()) {
            return null;
        }
        try (FileInputStream in = new FileInputStream(file)) {
            int version = in.read();
            int ivLength = in.read();
            if (version != VERSION || ivLength <= 0 || ivLength > 32) {
                clearInternal();
                return null;
            }
            byte[] iv = new byte[ivLength];
            if (readFully(in, iv) != ivLength) {
                clearInternal();
                return null;
            }
            byte[] ciphertext = readAll(in);
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(
                    Cipher.DECRYPT_MODE,
                    getOrCreateKey(),
                    new GCMParameterSpec(TAG_BITS, iv));
            return new String(cipher.doFinal(ciphertext), StandardCharsets.UTF_8);
        } catch (Exception e) {
            Log.w(TAG, "load failed: %s", e.getClass().getSimpleName());
            clearInternal();
            return null;
        }
    }

    @CalledByNative
    public static void clear() {
        clearInternal();
    }

    private static void clearInternal() {
        getFile().delete();
        try {
            KeyStore keyStore = KeyStore.getInstance(ANDROID_KEYSTORE);
            keyStore.load(null);
            if (keyStore.containsAlias(KEY_ALIAS)) {
                keyStore.deleteEntry(KEY_ALIAS);
            }
        } catch (Exception e) {
            Log.w(TAG, "clear key failed: %s", e.getClass().getSimpleName());
        }
    }

    private static File getFile() {
        Context context = ContextUtils.getApplicationContext();
        return new File(context.getFilesDir(), FILE_NAME);
    }

    private static SecretKey getOrCreateKey() throws Exception {
        KeyStore keyStore = KeyStore.getInstance(ANDROID_KEYSTORE);
        keyStore.load(null);
        if (keyStore.containsAlias(KEY_ALIAS)) {
            return (SecretKey) keyStore.getKey(KEY_ALIAS, null);
        }
        KeyGenerator generator =
                KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, ANDROID_KEYSTORE);
        generator.init(
                new KeyGenParameterSpec.Builder(
                                KEY_ALIAS,
                                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                        .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                        .setKeySize(256)
                        .build());
        return generator.generateKey();
    }

    private static int readFully(FileInputStream in, byte[] buffer) throws IOException {
        int offset = 0;
        while (offset < buffer.length) {
            int read = in.read(buffer, offset, buffer.length - offset);
            if (read < 0) {
                break;
            }
            offset += read;
        }
        return offset;
    }

    private static byte[] readAll(FileInputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buffer = new byte[4096];
        int read;
        while ((read = in.read(buffer)) > 0) {
            out.write(buffer, 0, read);
        }
        return out.toByteArray();
    }
}
