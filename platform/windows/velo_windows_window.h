// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_WINDOW_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_WINDOW_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "ui/aura/window_tree_host_observer.h"
#include "ui/gfx/native_ui_types.h"
#include "velo/platform/windows/velo_windows_aura_context.h"

namespace content {
class WebContents;
}

namespace wm {
class CompoundEventFilter;
}

namespace velo::windows {

// Native top-level window hosting one content::WebContents.
class VeloWindowsWindow : public aura::WindowTreeHostObserver {
 public:
  VeloWindowsWindow(VeloWindowsAuraContext* aura_context,
                    std::unique_ptr<content::WebContents> web_contents);
  VeloWindowsWindow(const VeloWindowsWindow&) = delete;
  VeloWindowsWindow& operator=(const VeloWindowsWindow&) = delete;
  ~VeloWindowsWindow() override;

  void SetTitle(const std::u16string& title);
  void Show();
  void SetCloseCallback(base::OnceClosure on_close);

  content::WebContents* web_contents() { return web_contents_.get(); }
  gfx::NativeWindow GetNativeWindow();

 private:
  // aura::WindowTreeHostObserver:
  void OnHostCloseRequested(aura::WindowTreeHost* host) override;

  std::unique_ptr<VeloWindowsAuraContext::ContextualizedWindowTreeHost> host_;
  std::unique_ptr<content::WebContents> web_contents_;
  std::unique_ptr<wm::CompoundEventFilter> event_filter_;
  base::OnceClosure close_callback_;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_WINDOW_H_
