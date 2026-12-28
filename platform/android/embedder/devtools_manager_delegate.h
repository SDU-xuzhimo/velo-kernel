// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_EMBEDDER_DEVTOOLS_MANAGER_DELEGATE_H_
#define VELO_PLATFORM_ANDROID_EMBEDDER_DEVTOOLS_MANAGER_DELEGATE_H_

#include <memory>

#include "content/public/browser/devtools_manager_delegate.h"

namespace content {
class BrowserContext;
}

namespace velo {

// Starts/stops a minimal DevTools discovery server on the Android abstract unix
// socket "velo_devtools_remote". Connect from desktop Chrome:
//   adb forward tcp:9222 localabstract:velo_devtools_remote
//   chrome://inspect -> Configure... -> localhost:9222
void StartVeloDevToolsServer(content::BrowserContext* browser_context);
void StopVeloDevToolsServer();

class VeloDevToolsManagerDelegate : public content::DevToolsManagerDelegate {
 public:
  VeloDevToolsManagerDelegate();
  VeloDevToolsManagerDelegate(const VeloDevToolsManagerDelegate&) = delete;
  VeloDevToolsManagerDelegate& operator=(const VeloDevToolsManagerDelegate&) =
      delete;
  ~VeloDevToolsManagerDelegate() override;

  // content::DevToolsManagerDelegate:
  content::BrowserContext* GetDefaultBrowserContext() override;
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_EMBEDDER_DEVTOOLS_MANAGER_DELEGATE_H_
