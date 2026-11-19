// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/secure_storage/android_secure_token_store.h"

#include <optional>
#include <string>
#include <utility>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "velo/core/services/auth/session_json.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/SecureTokenStore_jni.h"

using base::android::AttachCurrentThread;
using base::android::ConvertJavaStringToUTF8;
using base::android::ConvertUTF8ToJavaString;

namespace velo {

AndroidSecureTokenStore::AndroidSecureTokenStore() = default;
AndroidSecureTokenStore::~AndroidSecureTokenStore() = default;

void AndroidSecureTokenStore::Load(TokenStoreLoadCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&AndroidSecureTokenStore::LoadSync),
      base::BindOnce(&AndroidSecureTokenStore::RunLoad,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void AndroidSecureTokenStore::Save(const StoredSession& session,
                                   TokenStoreSaveCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&AndroidSecureTokenStore::SaveSync, session),
      base::BindOnce(&AndroidSecureTokenStore::RunSave,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void AndroidSecureTokenStore::Clear(TokenStoreClearCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&AndroidSecureTokenStore::ClearSync),
      base::BindOnce(&AndroidSecureTokenStore::RunClear,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

std::optional<StoredSession> AndroidSecureTokenStore::LoadSync() {
  JNIEnv* env = AttachCurrentThread();
  auto json = Java_SecureTokenStore_load(env);
  if (json.is_null()) {
    return std::nullopt;
  }
  return DeserializeStoredSession(ConvertJavaStringToUTF8(env, json));
}

bool AndroidSecureTokenStore::SaveSync(StoredSession session) {
  std::string json = SerializeStoredSession(session);
  if (json.empty()) {
    return false;
  }
  JNIEnv* env = AttachCurrentThread();
  auto jjson = ConvertUTF8ToJavaString(env, json);
  return Java_SecureTokenStore_save(env, jjson);
}

bool AndroidSecureTokenStore::ClearSync() {
  JNIEnv* env = AttachCurrentThread();
  Java_SecureTokenStore_clear(env);
  return true;
}

void AndroidSecureTokenStore::RunLoad(
    base::WeakPtr<AndroidSecureTokenStore> self,
    TokenStoreLoadCallback callback,
    std::optional<StoredSession> session) {
  if (!self) {
    return;
  }
  std::move(callback).Run(std::move(session));
}

void AndroidSecureTokenStore::RunSave(
    base::WeakPtr<AndroidSecureTokenStore> self,
    TokenStoreSaveCallback callback,
    bool success) {
  if (!self) {
    return;
  }
  std::move(callback).Run(success);
}

void AndroidSecureTokenStore::RunClear(
    base::WeakPtr<AndroidSecureTokenStore> self,
    TokenStoreClearCallback callback,
    bool /*ignored*/) {
  if (!self) {
    return;
  }
  std::move(callback).Run();
}

}  // namespace velo
