// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_AUTH_SESSION_JSON_H_
#define VELO_CORE_SERVICES_AUTH_SESSION_JSON_H_

#include <optional>
#include <string>
#include <string_view>

#include "velo/core/services/auth/token_store.h"

namespace velo {

// StoredSession 的 JSON 编码。明文只在内存/加密存储内部使用，不得写日志。
std::string SerializeStoredSession(const StoredSession& session);
std::optional<StoredSession> DeserializeStoredSession(std::string_view json);

}  // namespace velo

#endif  // VELO_CORE_SERVICES_AUTH_SESSION_JSON_H_
