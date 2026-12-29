// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_AURA_CONTEXT_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_AURA_CONTEXT_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/types/pass_key.h"

namespace aura {
class WindowTreeHost;
namespace client {
class WindowParentingClient;
}
}

namespace display {
class Screen;
}

namespace wm {
class CursorManager;
class FocusController;
}

namespace velo::windows {

// Owns the Windows/Aura services needed for a normal top-level window:
// display::Screen, focus/activation, cursor handling.
class VeloWindowsAuraContext {
 public:
  class ContextualizedWindowTreeHost {
   public:
    ContextualizedWindowTreeHost(
        base::PassKey<VeloWindowsAuraContext>,
        VeloWindowsAuraContext* context,
        std::unique_ptr<aura::WindowTreeHost> window_tree_host);
    ContextualizedWindowTreeHost(const ContextualizedWindowTreeHost&) = delete;
    ContextualizedWindowTreeHost& operator=(
        const ContextualizedWindowTreeHost&) = delete;
    ~ContextualizedWindowTreeHost();

    aura::WindowTreeHost* window_tree_host() { return window_tree_host_.get(); }

   private:
    raw_ptr<VeloWindowsAuraContext> context_;
    std::unique_ptr<aura::WindowTreeHost> window_tree_host_;
    std::unique_ptr<aura::client::WindowParentingClient>
        window_parenting_client_;
  };

  VeloWindowsAuraContext();
  VeloWindowsAuraContext(const VeloWindowsAuraContext&) = delete;
  VeloWindowsAuraContext& operator=(const VeloWindowsAuraContext&) = delete;
  ~VeloWindowsAuraContext();

  std::unique_ptr<ContextualizedWindowTreeHost> CreateWindowTreeHost();

 private:
  class NativeCursorManager;

  void InitializeWindowTreeHost(aura::WindowTreeHost* host);
  void UninitializeWindowTreeHost(aura::WindowTreeHost* host);

  std::unique_ptr<display::Screen> screen_;
  std::unique_ptr<wm::FocusController> focus_controller_;
  std::unique_ptr<wm::CursorManager> cursor_manager_;
  raw_ptr<NativeCursorManager> native_cursor_manager_;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_AURA_CONTEXT_H_
