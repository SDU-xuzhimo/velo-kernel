// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/dialogs/velo_windows_file_dialog.h"

#include <windows.h>
#include <shellapi.h>

#include <optional>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/mime_util.h"
#include "ui/shell_dialogs/select_file_policy.h"
#include "ui/shell_dialogs/selected_file_info.h"

namespace velo::windows {

PickedUploadFile::PickedUploadFile() = default;
PickedUploadFile::PickedUploadFile(const PickedUploadFile&) = default;
PickedUploadFile& PickedUploadFile::operator=(const PickedUploadFile&) =
    default;
PickedUploadFile::~PickedUploadFile() = default;

VeloWindowsFileDialog::VeloWindowsFileDialog() {
  dialog_ = ui::SelectFileDialog::Create(this, nullptr);
}

VeloWindowsFileDialog::~VeloWindowsFileDialog() {
  if (dialog_) {
    dialog_->ListenerDestroyed();
  }
}

void VeloWindowsFileDialog::PickUploadFile(gfx::NativeWindow owner,
                                           PickUploadCallback callback) {
  if (pick_upload_callback_ || pick_save_callback_) {
    std::move(callback).Run(PickedUploadFile());
    return;
  }
  save_mode_ = false;
  pick_upload_callback_ = std::move(callback);
  dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_OPEN_FILE, u"Select file",
      base::FilePath(), /*file_types=*/nullptr, /*file_type_index=*/0,
      FILE_PATH_LITERAL(""), owner, /*caller=*/nullptr);
}

void VeloWindowsFileDialog::PickSaveFile(gfx::NativeWindow owner,
                                         const std::string& default_name,
                                         PickSaveCallback callback) {
  if (pick_upload_callback_ || pick_save_callback_) {
    std::move(callback).Run(std::string());
    return;
  }
  save_mode_ = true;
  pick_save_callback_ = std::move(callback);
  dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_SAVEAS_FILE, u"Save file",
      base::FilePath::FromUTF8Unsafe(default_name),
      /*file_types=*/nullptr, /*file_type_index=*/0,
      FILE_PATH_LITERAL(""), owner, /*caller=*/nullptr);
}

void VeloWindowsFileDialog::FileSelected(const ui::SelectedFileInfo& file,
                                         int /*index*/) {
  const base::FilePath path = file.path();
  if (save_mode_) {
    std::move(pick_save_callback_).Run(path.AsUTF8Unsafe());
    return;
  }

  PickedUploadFile picked;
  picked.path = path.AsUTF8Unsafe();
  picked.name = path.BaseName().AsUTF8Unsafe();
  picked.mime = "application/octet-stream";
  net::GetMimeTypeFromFile(path, &picked.mime);
  if (std::optional<int64_t> size = base::GetFileSize(path)) {
    picked.size_bytes = *size;
  }
  std::move(pick_upload_callback_).Run(std::move(picked));
}

void VeloWindowsFileDialog::FileSelectionCanceled() {
  if (save_mode_) {
    std::move(pick_save_callback_).Run(std::string());
  } else {
    std::move(pick_upload_callback_).Run(PickedUploadFile());
  }
}

// static
bool VeloWindowsFileDialog::OpenLocalPath(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  const std::wstring wide_path = base::UTF8ToWide(path);
  const HINSTANCE result = ::ShellExecuteW(
      nullptr, L"open", wide_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(result) > 32;
}

}  // namespace velo::windows
