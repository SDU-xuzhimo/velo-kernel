// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_AUTH_IN_MEMORY_TOKEN_STORE_H_
#define VELO_CORE_SERVICES_AUTH_IN_MEMORY_TOKEN_STORE_H_

#include <optional>

#include "velo/core/services/auth/token_store.h"

namespace velo {

// 内存实现，用于测试/无持久化场景。回调仍在调用方 Sequence 上异步执行。
class InMemoryTokenStore : public TokenStore {
 public:
  InMemoryTokenStore();
  explicit InMemoryTokenStore(StoredSession session);
  ~InMemoryTokenStore() override;

  // TokenStore:
  void Load(TokenStoreLoadCallback callback) override;
  void Save(const StoredSession& session,
            TokenStoreSaveCallback callback) override;
  void Clear(TokenStoreClearCallback callback) override;

 private:
  std::optional<StoredSession> session_;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_AUTH_IN_MEMORY_TOKEN_STORE_H_
