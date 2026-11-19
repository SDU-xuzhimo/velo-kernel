// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_SECURE_STORAGE_ANDROID_SECURE_TOKEN_STORE_H_
#define VELO_PLATFORM_ANDROID_SECURE_STORAGE_ANDROID_SECURE_TOKEN_STORE_H_

#include <optional>

#include "base/memory/weak_ptr.h"
#include "velo/core/services/auth/token_store.h"

namespace velo {

// Android Keystore + AES/GCM 凭证存储的 native 适配器。
// Keystore/文件 I/O 在后台线程执行，回调回到调用方 Sequence。
class AndroidSecureTokenStore : public TokenStore {
 public:
  AndroidSecureTokenStore();
  AndroidSecureTokenStore(const AndroidSecureTokenStore&) = delete;
  AndroidSecureTokenStore& operator=(const AndroidSecureTokenStore&) = delete;
  ~AndroidSecureTokenStore() override;

  // TokenStore:
  void Load(TokenStoreLoadCallback callback) override;
  void Save(const StoredSession& session,
            TokenStoreSaveCallback callback) override;
  void Clear(TokenStoreClearCallback callback) override;

 private:
  static std::optional<StoredSession> LoadSync();
  static bool SaveSync(StoredSession session);
  static bool ClearSync();

  static void RunLoad(base::WeakPtr<AndroidSecureTokenStore> self,
                      TokenStoreLoadCallback callback,
                      std::optional<StoredSession> session);
  static void RunSave(base::WeakPtr<AndroidSecureTokenStore> self,
                      TokenStoreSaveCallback callback,
                      bool success);
  static void RunClear(base::WeakPtr<AndroidSecureTokenStore> self,
                       TokenStoreClearCallback callback,
                       bool ignored);

  // 必须是最后一个成员。
  base::WeakPtrFactory<AndroidSecureTokenStore> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_SECURE_STORAGE_ANDROID_SECURE_TOKEN_STORE_H_
