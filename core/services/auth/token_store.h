// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_AUTH_TOKEN_STORE_H_
#define VELO_CORE_SERVICES_AUTH_TOKEN_STORE_H_

#include <cstdint>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "velo/core/services/identity/device.h"
#include "velo/core/services/identity/user.h"

namespace velo {

// 本地持久化的登录会话。只用于客户端恢复；服务端始终是有效性权威。
struct StoredSession {
  StoredSession();
  StoredSession(const StoredSession&);
  StoredSession& operator=(const StoredSession&);
  ~StoredSession();

  std::string id;
  std::string token;
  int64_t expires_at_ms = 0;
  int64_t absolute_expires_at_ms = 0;
  User user;
  Device device;
};

using TokenStoreLoadCallback =
    base::OnceCallback<void(std::optional<StoredSession>)>;
using TokenStoreSaveCallback = base::OnceCallback<void(bool)>;
using TokenStoreClearCallback = base::OnceCallback<void()>;

// 凭证持久化接口：只负责读写，不做认证判断。
class TokenStore {
 public:
  virtual ~TokenStore() = default;

  virtual void Load(TokenStoreLoadCallback callback) = 0;
  virtual void Save(const StoredSession& session,
                    TokenStoreSaveCallback callback) = 0;
  virtual void Clear(TokenStoreClearCallback callback) = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_AUTH_TOKEN_STORE_H_
