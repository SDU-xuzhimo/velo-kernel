// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_RUNTIME_VELO_WINDOWS_RUNTIME_FACTORY_H_
#define VELO_PLATFORM_WINDOWS_RUNTIME_VELO_WINDOWS_RUNTIME_FACTORY_H_

#include <memory>

namespace content {
class BrowserContext;
}

namespace velo {
class VeloRuntime;
}

namespace velo::windows {

// Builds the Windows runtime configuration and dependencies from command-line
// switches, %LOCALAPPDATA%\Velo and the browser context, then calls
// CreateVeloRuntime().
std::unique_ptr<VeloRuntime> CreateWindowsVeloRuntime(
    content::BrowserContext* browser_context);

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_RUNTIME_VELO_WINDOWS_RUNTIME_FACTORY_H_
