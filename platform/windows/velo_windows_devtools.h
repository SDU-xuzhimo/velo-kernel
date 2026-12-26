// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_DEVTOOLS_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_DEVTOOLS_H_

namespace content {
class BrowserContext;
}

namespace velo::windows {

// Starts a localhost-only DevTools remote debugging server.
// Default port is 9222; override with --remote-debugging-port=N.
void StartVeloDevToolsServer(content::BrowserContext* browser_context);
void StopVeloDevToolsServer();

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_DEVTOOLS_H_
