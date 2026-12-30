// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/embedder/velo_windows_paths.h"

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"

namespace velo::windows {

base::FilePath GetVeloUserDataDir() {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (command_line && command_line->HasSwitch("velo-user-data-dir")) {
    base::FilePath override_dir =
        command_line->GetSwitchValuePath("velo-user-data-dir");
    if (!override_dir.empty()) {
      return override_dir;
    }
  }
  base::FilePath base_dir;
  if (!base::PathService::Get(base::DIR_LOCAL_APP_DATA, &base_dir) ||
      base_dir.empty()) {
    if (!base::PathService::Get(base::DIR_TEMP, &base_dir)) {
      return base::FilePath();
    }
  }
  return base_dir.Append(FILE_PATH_LITERAL("Velo"));
}

base::FilePath GetVeloChromiumDataDir() {
  return GetVeloUserDataDir().Append(FILE_PATH_LITERAL("chromium"));
}

base::FilePath GetVeloLogFilePath() {
  return GetVeloUserDataDir()
      .Append(FILE_PATH_LITERAL("logs"))
      .Append(FILE_PATH_LITERAL("velo.log"));
}

bool EnsureVeloUserDataDirs() {
  const base::FilePath user_data = GetVeloUserDataDir();
  if (user_data.empty()) {
    return false;
  }
  const base::FilePath logs_dir =
      GetVeloUserDataDir().Append(FILE_PATH_LITERAL("logs"));
  return base::CreateDirectory(user_data) &&
         base::CreateDirectory(GetVeloChromiumDataDir()) &&
         base::CreateDirectory(logs_dir);
}

}  // namespace velo::windows
