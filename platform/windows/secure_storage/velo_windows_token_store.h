// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_SECURE_STORAGE_VELO_WINDOWS_TOKEN_STORE_H_
#define VELO_PLATFORM_WINDOWS_SECURE_STORAGE_VELO_WINDOWS_TOKEN_STORE_H_

#include <optional>

#include "base/memory/weak_ptr.h"
#include "velo/core/services/auth/token_store.h"

namespace velo::windows {

// Windows DPAPI-backed session storage. The serialized session is encrypted
// with CryptProtectData and written under %LOCALAPPDATA%\Velo\session.dat.
class VeloWindowsTokenStore : public TokenStore {
 public:
  VeloWindowsTokenStore();
  VeloWindowsTokenStore(const VeloWindowsTokenStore&) = delete;
  VeloWindowsTokenStore& operator=(const VeloWindowsTokenStore&) = delete;
  ~VeloWindowsTokenStore() override;

  // TokenStore:
  void Load(TokenStoreLoadCallback callback) override;
  void Save(const StoredSession& session,
            TokenStoreSaveCallback callback) override;
  void Clear(TokenStoreClearCallback callback) override;

 private:
  static std::optional<StoredSession> LoadSync();
  static bool SaveSync(const StoredSession& session);
  static bool ClearSync();

  static void RunLoad(base::WeakPtr<VeloWindowsTokenStore> self,
                      TokenStoreLoadCallback callback,
                      std::optional<StoredSession> session);
  static void RunSave(base::WeakPtr<VeloWindowsTokenStore> self,
                      TokenStoreSaveCallback callback,
                      bool success);
  static void RunClear(base::WeakPtr<VeloWindowsTokenStore> self,
                       TokenStoreClearCallback callback,
                       bool ignored);

  // 必须是最后一个成员。
  base::WeakPtrFactory<VeloWindowsTokenStore> weak_factory_{this};
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_SECURE_STORAGE_VELO_WINDOWS_TOKEN_STORE_H_
