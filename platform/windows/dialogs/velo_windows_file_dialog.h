// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_DIALOGS_VELO_WINDOWS_FILE_DIALOG_H_
#define VELO_PLATFORM_WINDOWS_DIALOGS_VELO_WINDOWS_FILE_DIALOG_H_

#include <cstdint>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/shell_dialogs/select_file_dialog.h"

namespace ui {
struct SelectedFileInfo;
}

namespace velo::windows {

struct PickedUploadFile {
  PickedUploadFile();
  PickedUploadFile(const PickedUploadFile&);
  PickedUploadFile& operator=(const PickedUploadFile&);
  ~PickedUploadFile();

  std::string path;
  std::string name;
  std::string mime;
  int64_t size_bytes = 0;
};

// Async native Windows file dialogs backed by ui::SelectFileDialog.
// ui::SelectFileDialog shows the actual IFileOpenDialog/IFileSaveDialog on a
// dedicated COM STA task runner and invokes the listener on the UI thread.
class VeloWindowsFileDialog : public ui::SelectFileDialog::Listener {
 public:
  VeloWindowsFileDialog();
  VeloWindowsFileDialog(const VeloWindowsFileDialog&) = delete;
  VeloWindowsFileDialog& operator=(const VeloWindowsFileDialog&) = delete;
  ~VeloWindowsFileDialog() override;

  using PickUploadCallback = base::OnceCallback<void(PickedUploadFile)>;
  using PickSaveCallback = base::OnceCallback<void(std::string)>;

  void PickUploadFile(gfx::NativeWindow owner, PickUploadCallback callback);
  void PickSaveFile(gfx::NativeWindow owner,
                    const std::string& default_name,
                    PickSaveCallback callback);

  // Opens a local file with the default Windows application.
  static bool OpenLocalPath(const std::string& path);

 private:
  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;

  scoped_refptr<ui::SelectFileDialog> dialog_;
  bool save_mode_ = false;
  PickUploadCallback pick_upload_callback_;
  PickSaveCallback pick_save_callback_;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_DIALOGS_VELO_WINDOWS_FILE_DIALOG_H_
