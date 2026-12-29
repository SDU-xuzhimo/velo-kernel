// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_IDENTITY_VELO_WINDOWS_DEVICE_H_
#define VELO_PLATFORM_WINDOWS_IDENTITY_VELO_WINDOWS_DEVICE_H_

#include "velo/core/services/identity/device.h"

namespace velo::windows {

// Returns the stable Windows installation identity. The device id is persisted
// under %LOCALAPPDATA%\Velo\device_id.
Device GetWindowsDevice();

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_IDENTITY_VELO_WINDOWS_DEVICE_H_
