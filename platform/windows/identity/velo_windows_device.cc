// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/identity/velo_windows_device.h"

#include <windows.h>

#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "velo/platform/windows/embedder/velo_windows_paths.h"

namespace velo::windows {

namespace {

constexpr char kDeviceIdFileName[] = "device_id";

std::string GetComputerNameString() {
  wchar_t buffer[MAX_COMPUTERNAME_LENGTH + 1] = {};
  DWORD length = MAX_COMPUTERNAME_LENGTH + 1;
  if (::GetComputerNameW(buffer, &length) && length > 0) {
    return base::WideToUTF8(std::wstring(buffer, length));
  }
  return "Windows PC";
}

std::string LoadOrCreateDeviceId() {
  const base::FilePath path =
      GetVeloUserDataDir().AppendASCII(kDeviceIdFileName);
  std::string device_id;
  if (base::ReadFileToString(path, &device_id)) {
    base::TrimWhitespaceASCII(device_id, base::TRIM_ALL, &device_id);
  }
  if (!device_id.empty()) {
    return device_id;
  }
  device_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  if (!base::WriteFile(path, device_id)) {
    // Still return an in-memory id; next launch will generate a new one until
    // the user data directory becomes writable.
  }
  return device_id;
}

}  // namespace

Device GetWindowsDevice() {
  Device device;
  device.id = LoadOrCreateDeviceId();
  device.name = GetComputerNameString();
  device.platform = "windows";
  return device;
}

}  // namespace velo::windows
