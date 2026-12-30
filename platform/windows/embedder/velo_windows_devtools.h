// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_EMBEDDER_DEVTOOLS_H_
#define VELO_PLATFORM_WINDOWS_EMBEDDER_DEVTOOLS_H_

namespace content {
class BrowserContext;
}

namespace velo::windows {

// Starts a localhost-only DevTools remote debugging server when explicitly
// enabled with --remote-debugging-port=N. Disabled by default for production.
void StartVeloDevToolsServer(content::BrowserContext* browser_context);
void StopVeloDevToolsServer();

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_EMBEDDER_DEVTOOLS_H_
