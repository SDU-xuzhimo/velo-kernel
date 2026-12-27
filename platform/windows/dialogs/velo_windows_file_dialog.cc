// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/dialogs/velo_windows_file_dialog.h"

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <cwchar>

#include <optional>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/mime_util.h"

namespace velo::windows {

namespace {

constexpr DWORD kFileBufferChars = 32768;

}  // namespace

PickedUploadFile::PickedUploadFile() = default;
PickedUploadFile::PickedUploadFile(const PickedUploadFile&) = default;
PickedUploadFile& PickedUploadFile::operator=(const PickedUploadFile&) =
    default;
PickedUploadFile::~PickedUploadFile() = default;

PickedUploadFile PickUploadFile() {
  std::wstring buffer(kFileBufferChars, L'\0');
  OPENFILENAMEW ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = ::GetActiveWindow();
  if (!ofn.hwndOwner) {
    ofn.hwndOwner = ::GetForegroundWindow();
  }
  ofn.lpstrFilter = L"All files\0*.*\0Images\0*.png;*.jpg;*.jpeg;*.gif;*.webp\0"
                    L"Documents\0*.pdf;*.txt;*.md\0";
  ofn.lpstrFile = buffer.data();
  ofn.nMaxFile = static_cast<DWORD>(buffer.size());
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
              OFN_EXPLORER;
  if (!::GetOpenFileNameW(&ofn)) {
    return {};
  }
  const std::wstring selected(buffer.c_str());
  if (selected.empty()) {
    return {};
  }
  const base::FilePath path(selected);
  PickedUploadFile result;
  result.path = path.AsUTF8Unsafe();
  result.name = path.BaseName().AsUTF8Unsafe();
  result.mime = "application/octet-stream";
  net::GetMimeTypeFromFile(path, &result.mime);
  if (std::optional<int64_t> size = base::GetFileSize(path)) {
    result.size_bytes = *size;
  }
  return result;
}

std::string PickSaveFilePath(const std::string& default_name) {
  std::wstring buffer(kFileBufferChars, L'\0');
  const std::wstring default_name_wide = base::UTF8ToWide(default_name);
  if (!default_name_wide.empty() &&
      default_name_wide.size() + 1 < buffer.size()) {
    std::wcsncpy(buffer.data(), default_name_wide.c_str(), buffer.size() - 1);
  }
  OPENFILENAMEW ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = ::GetActiveWindow();
  if (!ofn.hwndOwner) {
    ofn.hwndOwner = ::GetForegroundWindow();
  }
  ofn.lpstrFile = buffer.data();
  ofn.nMaxFile = static_cast<DWORD>(buffer.size());
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
              OFN_EXPLORER;
  if (!::GetSaveFileNameW(&ofn)) {
    return {};
  }
  return base::FilePath(std::wstring(buffer.c_str())).AsUTF8Unsafe();
}

bool OpenLocalPath(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  const std::wstring wide_path = base::UTF8ToWide(path);
  const HINSTANCE result = ::ShellExecuteW(
      nullptr, L"open", wide_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(result) > 32;
}

}  // namespace velo::windows
