// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_PATHS_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_PATHS_H_

#include "base/files/file_path.h"

namespace velo::windows {

// %LOCALAPPDATA%\Velo
base::FilePath GetVeloUserDataDir();

// %LOCALAPPDATA%\Velo\chromium
base::FilePath GetVeloChromiumDataDir();

// %LOCALAPPDATA%\Velo\logs\velo.log
base::FilePath GetVeloLogFilePath();

// Creates the directories needed at startup. Returns true on success.
bool EnsureVeloUserDataDirs();

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_PATHS_H_
