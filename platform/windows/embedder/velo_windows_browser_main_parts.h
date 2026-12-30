// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_EMBEDDER_BROWSER_MAIN_PARTS_H_
#define VELO_PLATFORM_WINDOWS_EMBEDDER_BROWSER_MAIN_PARTS_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/browser_main_parts.h"

namespace base {
class RunLoop;
}

namespace velo::windows {

class VeloWindowsAuraContext;
class VeloWindowsBrowserContext;
class VeloWindowsRuntimeHost;
class VeloWindowsTray;
class VeloWindowsWindow;

class VeloWindowsBrowserMainParts : public content::BrowserMainParts {
 public:
  VeloWindowsBrowserMainParts();
  VeloWindowsBrowserMainParts(const VeloWindowsBrowserMainParts&) = delete;
  VeloWindowsBrowserMainParts& operator=(const VeloWindowsBrowserMainParts&) =
      delete;
  ~VeloWindowsBrowserMainParts() override;

  // content::BrowserMainParts:
  int PreMainMessageLoopRun() override;
  void WillRunMainMessageLoop(
      std::unique_ptr<base::RunLoop>& run_loop) override;
  void PostMainMessageLoopRun() override;

  VeloWindowsBrowserContext* browser_context() {
    return browser_context_.get();
  }
  VeloWindowsRuntimeHost* runtime_host() { return runtime_host_.get(); }
  VeloWindowsWindow* window() { return window_.get(); }

 private:
  void CreateMainWindow();
  void OnWindowCloseRequested();
  void ShowMainWindow();
  void QuitFromTray();
  void OnWindowClosed();
  void QuitMessageLoop();

  std::unique_ptr<VeloWindowsBrowserContext> browser_context_;
  std::unique_ptr<VeloWindowsRuntimeHost> runtime_host_;
  std::unique_ptr<VeloWindowsAuraContext> aura_context_;
  std::unique_ptr<VeloWindowsWindow> window_;
  std::unique_ptr<VeloWindowsTray> tray_;
  base::OnceClosure quit_closure_;
  base::WeakPtrFactory<VeloWindowsBrowserMainParts> weak_factory_{this};
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_EMBEDDER_BROWSER_MAIN_PARTS_H_
