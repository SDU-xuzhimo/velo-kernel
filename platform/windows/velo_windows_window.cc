// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/velo_windows_window.h"

#include <utility>

#include "content/public/browser/web_contents.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/aura/window_tree_host_platform.h"
#include "ui/platform_window/platform_window.h"
#include "ui/wm/core/compound_event_filter.h"

namespace velo::windows {

VeloWindowsWindow::VeloWindowsWindow(
    VeloWindowsAuraContext* aura_context,
    std::unique_ptr<content::WebContents> web_contents)
    : web_contents_(std::move(web_contents)) {
  host_ = aura_context->CreateWindowTreeHost();
  event_filter_ = std::make_unique<wm::CompoundEventFilter>();

  aura::WindowTreeHost* window_tree_host = host_->window_tree_host();
  aura::Window* root_window = window_tree_host->window()->GetRootWindow();
  aura::Window* web_contents_window = web_contents_->GetNativeView();
  root_window->AddChild(web_contents_window);
  root_window->AddPreTargetHandler(event_filter_.get());
  window_tree_host->AddObserver(this);
}

VeloWindowsWindow::~VeloWindowsWindow() {
  if (host_) {
    aura::WindowTreeHost* window_tree_host = host_->window_tree_host();
    window_tree_host->RemoveObserver(this);
    aura::Window* root_window = window_tree_host->window()->GetRootWindow();
    if (root_window && event_filter_) {
      root_window->RemovePreTargetHandler(event_filter_.get());
    }
  }
}

gfx::NativeWindow VeloWindowsWindow::GetNativeWindow() {
  return host_->window_tree_host()->window();
}

void VeloWindowsWindow::SetTitle(const std::u16string& title) {
  aura::WindowTreeHost* window_tree_host = host_->window_tree_host();
  window_tree_host->window()->SetTitle(title);
  if (auto* platform_host =
          aura::WindowTreeHostPlatform::GetHostForWindow(
              window_tree_host->window())) {
    platform_host->platform_window()->SetTitle(title);
  }
}

void VeloWindowsWindow::Show() {
  web_contents_->GetNativeView()->Show();
  aura::WindowTreeHost* window_tree_host = host_->window_tree_host();
  window_tree_host->window()->Show();
  window_tree_host->Show();
}

void VeloWindowsWindow::SetCloseCallback(base::OnceClosure on_close) {
  close_callback_ = std::move(on_close);
}

void VeloWindowsWindow::OnHostCloseRequested(aura::WindowTreeHost* host) {
  if (close_callback_) {
    std::move(close_callback_).Run();
  }
}

}  // namespace velo::windows
