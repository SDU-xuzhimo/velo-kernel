// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/velo_windows_aura_context.h"

#include <algorithm>
#include <optional>

#include "base/containers/flat_set.h"
#include "base/notimplemented.h"
#include "ui/aura/client/cursor_client.h"
#include "ui/aura/client/default_capture_client.h"
#include "ui/aura/client/focus_client.h"
#include "ui/aura/client/window_parenting_client.h"
#include "ui/aura/layout_manager.h"
#include "ui/aura/window.h"
#include "ui/aura/window_event_dispatcher.h"
#include "ui/aura/window_tree_host.h"
#include "ui/display/screen.h"
#include "ui/display/win/screen_win.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/size.h"
#include "ui/platform_window/platform_window_init_properties.h"
#include "ui/wm/core/base_focus_rules.h"
#include "ui/wm/core/cursor_loader.h"
#include "ui/wm/core/cursor_manager.h"
#include "ui/wm/core/focus_controller.h"
#include "ui/wm/core/native_cursor_manager.h"
#include "ui/wm/public/activation_client.h"

namespace velo::windows {

namespace {

class FocusRules : public wm::BaseFocusRules {
 public:
  FocusRules() = default;
  FocusRules(const FocusRules&) = delete;
  FocusRules& operator=(const FocusRules&) = delete;
  ~FocusRules() override = default;

 private:
  bool SupportsChildActivation(const aura::Window* window) const override {
    return true;
  }
};

class RootWindowParentingClient : public aura::client::WindowParentingClient {
 public:
  explicit RootWindowParentingClient(aura::Window* root_window)
      : root_window_(root_window) {
    aura::client::SetWindowParentingClient(root_window_, this);
  }
  RootWindowParentingClient(const RootWindowParentingClient&) = delete;
  RootWindowParentingClient& operator=(const RootWindowParentingClient&) =
      delete;
  ~RootWindowParentingClient() override {
    aura::client::SetWindowParentingClient(root_window_, nullptr);
  }

  aura::Window* GetDefaultParent(aura::Window* window,
                                 const gfx::Rect& bounds,
                                 const int64_t display_id) override {
    if (!capture_client_) {
      capture_client_ =
          std::make_unique<aura::client::DefaultCaptureClient>(root_window_);
    }
    return root_window_;
  }

 private:
  raw_ptr<aura::Window> root_window_;
  std::unique_ptr<aura::client::DefaultCaptureClient> capture_client_;
};

class FillLayout : public aura::LayoutManager {
 public:
  explicit FillLayout(aura::Window* root) : root_(root) {}
  FillLayout(const FillLayout&) = delete;
  FillLayout& operator=(const FillLayout&) = delete;
  ~FillLayout() override = default;

 private:
  void OnWindowResized() override {
    if (root_->bounds().IsEmpty()) {
      return;
    }
    for (aura::Window* child : root_->children()) {
      SetChildBoundsDirect(child, gfx::Rect(root_->bounds().size()));
    }
  }
  void OnWindowAddedToLayout(aura::Window* child) override {
    child->SetBounds(root_->bounds());
  }
  void OnWillRemoveWindowFromLayout(aura::Window*) override {}
  void OnWindowRemovedFromLayout(aura::Window*) override {}
  void OnChildWindowVisibilityChanged(aura::Window*, bool) override {}
  void SetChildBounds(aura::Window* child,
                      const gfx::Rect& requested_bounds) override {
    SetChildBoundsDirect(child, requested_bounds);
  }

  raw_ptr<aura::Window> root_;
};

// Windows implementation of display::Screen using Aura's platform windows.
class VeloScreenWin : public display::win::ScreenWin {
 public:
  VeloScreenWin() { display::Screen::SetScreenInstance(this); }
  VeloScreenWin(const VeloScreenWin&) = delete;
  VeloScreenWin& operator=(const VeloScreenWin&) = delete;
  ~VeloScreenWin() override { display::Screen::SetScreenInstance(nullptr); }

 private:
  HWND GetHWNDFromNativeWindow(gfx::NativeWindow window) const override {
    if (!window) {
      return nullptr;
    }
    aura::WindowTreeHost* host = window->GetHost();
    return host ? host->GetAcceleratedWidget() : nullptr;
  }

  gfx::NativeWindow GetNativeWindowFromHWND(HWND hwnd) const override {
    aura::WindowTreeHost* host =
        aura::WindowTreeHost::GetForAcceleratedWidget(hwnd);
    return host ? host->window() : gfx::NativeWindow();
  }

  bool IsNativeWindowOccluded(gfx::NativeWindow window) const override {
    if (!window || !window->GetHost()) {
      return false;
    }
    return window->GetHost()->GetNativeWindowOcclusionState() ==
           aura::Window::OcclusionState::OCCLUDED;
  }

  std::optional<bool> IsWindowOnCurrentVirtualDesktop(
      gfx::NativeWindow window) const override {
    if (!window || !window->GetHost()) {
      return std::nullopt;
    }
    return window->GetHost()->on_current_workspace();
  }
};

}  // namespace

class VeloWindowsAuraContext::NativeCursorManager
    : public wm::NativeCursorManager {
 public:
  NativeCursorManager() { aura::client::SetCursorShapeClient(&cursor_loader_); }
  NativeCursorManager(const NativeCursorManager&) = delete;
  NativeCursorManager& operator=(const NativeCursorManager&) = delete;
  ~NativeCursorManager() override = default;

  void AddHost(aura::WindowTreeHost* host) { hosts_.insert(host); }
  void RemoveHost(aura::WindowTreeHost* host) { hosts_.erase(host); }

 private:
  void SetDisplay(const display::Display& display,
                  wm::NativeCursorManagerDelegate* delegate) override {
    if (cursor_loader_.SetDisplay(display)) {
      SetCursor(delegate->GetCursor(), delegate);
    }
  }

  void SetCursor(gfx::NativeCursor cursor,
                 wm::NativeCursorManagerDelegate* delegate) override {
    gfx::NativeCursor new_cursor = cursor;
    cursor_loader_.SetPlatformCursor(&new_cursor);
    delegate->CommitCursor(new_cursor);
    if (delegate->IsCursorVisible()) {
      for (aura::WindowTreeHost* host : hosts_) {
        host->SetCursor(new_cursor);
      }
    }
  }

  void SetVisibility(bool visible,
                     wm::NativeCursorManagerDelegate* delegate) override {
    delegate->CommitVisibility(visible);
    if (visible) {
      SetCursor(delegate->GetCursor(), delegate);
    } else {
      gfx::NativeCursor invisible_cursor(ui::mojom::CursorType::kNone);
      cursor_loader_.SetPlatformCursor(&invisible_cursor);
      for (aura::WindowTreeHost* host : hosts_) {
        host->SetCursor(invisible_cursor);
      }
    }
    for (aura::WindowTreeHost* host : hosts_) {
      host->OnCursorVisibilityChanged(visible);
    }
  }

  void SetCursorSize(ui::CursorSize cursor_size,
                     wm::NativeCursorManagerDelegate* delegate) override {
    NOTIMPLEMENTED();
  }

  void SetLargeCursorSizeInDip(
      int large_cursor_size_in_dip,
      wm::NativeCursorManagerDelegate* delegate) override {
    NOTIMPLEMENTED();
  }

  void SetMouseEventsEnabled(
      bool enabled,
      wm::NativeCursorManagerDelegate* delegate) override {
    delegate->CommitMouseEventsEnabled(enabled);
    SetVisibility(delegate->IsCursorVisible(), delegate);
    for (aura::WindowTreeHost* host : hosts_) {
      host->dispatcher()->OnMouseEventsEnableStateChanged(enabled);
    }
  }

  void SetCursorColor(SkColor color,
                      wm::NativeCursorManagerDelegate* delegate) override {
    NOTIMPLEMENTED();
  }

  base::flat_set<raw_ptr<aura::WindowTreeHost, CtnExperimental>> hosts_;
  wm::CursorLoader cursor_loader_;
};

VeloWindowsAuraContext::ContextualizedWindowTreeHost::
    ContextualizedWindowTreeHost(
        base::PassKey<VeloWindowsAuraContext>,
        VeloWindowsAuraContext* context,
        std::unique_ptr<aura::WindowTreeHost> window_tree_host)
    : context_(context), window_tree_host_(std::move(window_tree_host)) {
  context_->InitializeWindowTreeHost(window_tree_host_.get());
  window_parenting_client_ =
      std::make_unique<RootWindowParentingClient>(window_tree_host_->window());
}

VeloWindowsAuraContext::ContextualizedWindowTreeHost::
    ~ContextualizedWindowTreeHost() {
  window_parenting_client_.reset();
  context_->UninitializeWindowTreeHost(window_tree_host_.get());
}

VeloWindowsAuraContext::VeloWindowsAuraContext()
    : screen_(std::make_unique<VeloScreenWin>()) {
  DCHECK(!display::Screen::Get() || display::Screen::Get() == screen_.get());
  focus_controller_ = std::make_unique<wm::FocusController>(new FocusRules());
  auto native_cursor_manager = std::make_unique<NativeCursorManager>();
  native_cursor_manager_ = native_cursor_manager.get();
  cursor_manager_ =
      std::make_unique<wm::CursorManager>(std::move(native_cursor_manager));
}

VeloWindowsAuraContext::~VeloWindowsAuraContext() = default;

std::unique_ptr<VeloWindowsAuraContext::ContextualizedWindowTreeHost>
VeloWindowsAuraContext::CreateWindowTreeHost() {
  ui::PlatformWindowInitProperties properties;
  // PlatformWindow bounds are in physical pixels. Convert the desired DIP size
  // and keep the window inside the primary display's work area.
  const display::Display primary =
      display::Screen::Get()->GetPrimaryDisplay();
  const double scale = primary.device_scale_factor();
  gfx::Size pixel_size(static_cast<int>(1180 * scale),
                       static_cast<int>(760 * scale));
  gfx::Rect work_pixels(static_cast<int>(primary.work_area().x() * scale),
                        static_cast<int>(primary.work_area().y() * scale),
                        static_cast<int>(primary.work_area().width() * scale),
                        static_cast<int>(primary.work_area().height() * scale));
  const int max_width = std::max(640, work_pixels.width() - 32);
  const int max_height = std::max(480, work_pixels.height() - 32);
  pixel_size.SetToMin(gfx::Size(max_width, max_height));
  const gfx::Point origin(
      work_pixels.x() + (work_pixels.width() - pixel_size.width()) / 2,
      work_pixels.y() + (work_pixels.height() - pixel_size.height()) / 2);
  properties.bounds = gfx::Rect(origin, pixel_size);
  auto host = aura::WindowTreeHost::Create(std::move(properties));
  return std::make_unique<ContextualizedWindowTreeHost>(
      base::PassKey<VeloWindowsAuraContext>(), this, std::move(host));
}

void VeloWindowsAuraContext::InitializeWindowTreeHost(
    aura::WindowTreeHost* host) {
  host->InitHost();
  aura::client::SetFocusClient(host->window(), focus_controller_.get());
  wm::SetActivationClient(host->window(), focus_controller_.get());
  host->window()->AddPreTargetHandler(focus_controller_.get());
  host->window()->SetLayoutManager(std::make_unique<FillLayout>(host->window()));

  native_cursor_manager_->AddHost(host);
  aura::client::SetCursorClient(host->window(), cursor_manager_.get());
}

void VeloWindowsAuraContext::UninitializeWindowTreeHost(
    aura::WindowTreeHost* host) {
  native_cursor_manager_->RemoveHost(host);
  host->window()->RemovePreTargetHandler(focus_controller_.get());
}

}  // namespace velo::windows
