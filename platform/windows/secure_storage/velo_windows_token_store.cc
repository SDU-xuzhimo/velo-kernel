// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/secure_storage/velo_windows_token_store.h"

#include <windows.h>

#include <optional>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/win/wincrypt_shim.h"
#include "velo/core/services/auth/session_json.h"
#include "velo/platform/windows/embedder/velo_windows_paths.h"

namespace velo::windows {

namespace {

constexpr char kSessionFileName[] = "session.dat";
constexpr char kDpapiEntropy[] = "velo-windows-session-v1";

base::FilePath SessionFilePath() {
  return GetVeloUserDataDir().AppendASCII(kSessionFileName);
}

bool ProtectString(const std::string& plaintext, std::string* ciphertext) {
  DATA_BLOB entropy = {};
  entropy.pbData =
      reinterpret_cast<BYTE*>(const_cast<char*>(kDpapiEntropy));
  entropy.cbData = static_cast<DWORD>(sizeof(kDpapiEntropy) - 1);

  DATA_BLOB input = {};
  input.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plaintext.data()));
  input.cbData = static_cast<DWORD>(plaintext.size());

  DATA_BLOB output = {};
  const BOOL ok = ::CryptProtectData(
      &input, L"Velo session", &entropy, nullptr, nullptr,
      CRYPTPROTECT_UI_FORBIDDEN, &output);
  if (!ok) {
    PLOG(ERROR) << "[velo.secure_storage] CryptProtectData failed";
    return false;
  }
  ciphertext->assign(reinterpret_cast<const char*>(output.pbData),
                     output.cbData);
  ::LocalFree(output.pbData);
  return true;
}

bool UnprotectString(const std::string& ciphertext, std::string* plaintext) {
  DATA_BLOB entropy = {};
  entropy.pbData =
      reinterpret_cast<BYTE*>(const_cast<char*>(kDpapiEntropy));
  entropy.cbData = static_cast<DWORD>(sizeof(kDpapiEntropy) - 1);

  DATA_BLOB input = {};
  input.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(ciphertext.data()));
  input.cbData = static_cast<DWORD>(ciphertext.size());

  DATA_BLOB output = {};
  const BOOL ok = ::CryptUnprotectData(
      &input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
      &output);
  if (!ok) {
    PLOG(WARNING) << "[velo.secure_storage] CryptUnprotectData failed";
    return false;
  }
  plaintext->assign(reinterpret_cast<const char*>(output.pbData),
                    output.cbData);
  ::LocalFree(output.pbData);
  return true;
}

}  // namespace

VeloWindowsTokenStore::VeloWindowsTokenStore() = default;
VeloWindowsTokenStore::~VeloWindowsTokenStore() = default;

void VeloWindowsTokenStore::Load(TokenStoreLoadCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&VeloWindowsTokenStore::LoadSync),
      base::BindOnce(&VeloWindowsTokenStore::RunLoad,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void VeloWindowsTokenStore::Save(const StoredSession& session,
                                 TokenStoreSaveCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&VeloWindowsTokenStore::SaveSync, session),
      base::BindOnce(&VeloWindowsTokenStore::RunSave,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void VeloWindowsTokenStore::Clear(TokenStoreClearCallback callback) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&VeloWindowsTokenStore::ClearSync),
      base::BindOnce(&VeloWindowsTokenStore::RunClear,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

std::optional<StoredSession> VeloWindowsTokenStore::LoadSync() {
  const base::FilePath path = SessionFilePath();
  if (!base::PathExists(path)) {
    return std::nullopt;
  }
  std::string ciphertext;
  if (!base::ReadFileToString(path, &ciphertext) || ciphertext.empty()) {
    return std::nullopt;
  }
  std::string plaintext;
  if (!UnprotectString(ciphertext, &plaintext)) {
    return std::nullopt;
  }
  return DeserializeStoredSession(plaintext);
}

bool VeloWindowsTokenStore::SaveSync(const StoredSession& session) {
  const std::string plaintext = SerializeStoredSession(session);
  if (plaintext.empty()) {
    return false;
  }
  std::string ciphertext;
  if (!ProtectString(plaintext, &ciphertext)) {
    return false;
  }
  const base::FilePath path = SessionFilePath();
  if (!base::CreateDirectory(path.DirName())) {
    return false;
  }
  const base::FilePath temp_path = path.AddExtension(FILE_PATH_LITERAL("tmp"));
  if (!base::WriteFile(temp_path, ciphertext)) {
    return false;
  }
  base::File::Error error = base::File::FILE_OK;
  if (!base::ReplaceFile(temp_path, path, &error)) {
    base::DeleteFile(temp_path);
    // No existing file on first save: direct rename is enough.
    if (!base::Move(temp_path, path)) {
      return false;
    }
  }
  return true;
}

bool VeloWindowsTokenStore::ClearSync() {
  const base::FilePath path = SessionFilePath();
  if (base::PathExists(path)) {
    return base::DeleteFile(path);
  }
  return true;
}

// static
void VeloWindowsTokenStore::RunLoad(
    base::WeakPtr<VeloWindowsTokenStore> self,
    TokenStoreLoadCallback callback,
    std::optional<StoredSession> session) {
  if (!self) {
    return;
  }
  std::move(callback).Run(std::move(session));
}

// static
void VeloWindowsTokenStore::RunSave(base::WeakPtr<VeloWindowsTokenStore> self,
                                    TokenStoreSaveCallback callback,
                                    bool success) {
  if (!self) {
    return;
  }
  std::move(callback).Run(success);
}

// static
void VeloWindowsTokenStore::RunClear(base::WeakPtr<VeloWindowsTokenStore> self,
                                     TokenStoreClearCallback callback,
                                     bool /*ignored*/) {
  if (!self) {
    return;
  }
  std::move(callback).Run();
}

}  // namespace velo::windows
