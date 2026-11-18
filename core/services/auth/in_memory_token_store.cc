// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/auth/in_memory_token_store.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"

namespace velo {

namespace {

void RunLoad(TokenStoreLoadCallback callback,
             std::optional<StoredSession> session) {
  std::move(callback).Run(std::move(session));
}

void RunSave(TokenStoreSaveCallback callback, bool success) {
  std::move(callback).Run(success);
}

void RunClear(TokenStoreClearCallback callback) {
  std::move(callback).Run();
}

}  // namespace

InMemoryTokenStore::InMemoryTokenStore() = default;

InMemoryTokenStore::InMemoryTokenStore(StoredSession session)
    : session_(std::move(session)) {}

InMemoryTokenStore::~InMemoryTokenStore() = default;

void InMemoryTokenStore::Load(TokenStoreLoadCallback callback) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&RunLoad, std::move(callback), session_));
}

void InMemoryTokenStore::Save(const StoredSession& session,
                              TokenStoreSaveCallback callback) {
  session_ = session;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&RunSave, std::move(callback), true));
}

void InMemoryTokenStore::Clear(TokenStoreClearCallback callback) {
  session_.reset();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&RunClear, std::move(callback)));
}

}  // namespace velo
