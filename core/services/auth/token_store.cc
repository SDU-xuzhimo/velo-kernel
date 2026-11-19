// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/auth/token_store.h"

namespace velo {

StoredSession::StoredSession() = default;
StoredSession::StoredSession(const StoredSession&) = default;
StoredSession& StoredSession::operator=(const StoredSession&) = default;
StoredSession::~StoredSession() = default;

}  // namespace velo
