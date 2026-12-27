// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_DIALOGS_VELO_WINDOWS_FILE_DIALOG_H_
#define VELO_PLATFORM_WINDOWS_DIALOGS_VELO_WINDOWS_FILE_DIALOG_H_

#include <cstdint>
#include <string>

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

// Shows a native Windows file-open dialog. Returns nullopt if cancelled.
PickedUploadFile PickUploadFile();

// Shows a native Windows save dialog. Returns empty string if cancelled.
std::string PickSaveFilePath(const std::string& default_name);

// Opens a local file with the default Windows application.
bool OpenLocalPath(const std::string& path);

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_DIALOGS_VELO_WINDOWS_FILE_DIALOG_H_
