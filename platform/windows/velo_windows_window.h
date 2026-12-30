// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_WINDOW_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_WINDOW_H_

#include <windows.h>

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/win/scoped_gdi_object.h"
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
  void SetCloseRequestCallback(base::RepeatingClosure on_close_request);

  // Custom frameless title bar window actions.
  void Minimize();
  bool ToggleMaximize();
  void Close();
  void Quit();
  void StartDrag();
  bool IsMaximizedWindow() const;
  void HideToTray();
  void ShowFromTray();
  HWND GetWindowHandle() const;

  content::WebContents* web_contents() { return web_contents_.get(); }
  gfx::NativeWindow GetNativeWindow();

 private:
  // aura::WindowTreeHostObserver:
  void OnHostCloseRequested(aura::WindowTreeHost* host) override;

  static LRESULT CALLBACK SubclassProc(HWND hwnd,
                                       UINT message,
                                       WPARAM w_param,
                                       LPARAM l_param,
                                       UINT_PTR subclass_id,
                                       DWORD_PTR ref_data);
  HWND GetHwnd() const;
  void SetupCustomFrame();
  void StartMaximizeAnimation(HWND hwnd);
  void StartRestoreAnimation(HWND hwnd);
  void AdvanceWindowAnimation(HWND hwnd);
  void CancelWindowAnimation(HWND hwnd);
  void EnterMaximizedState(HWND hwnd);

  std::unique_ptr<VeloWindowsAuraContext::ContextualizedWindowTreeHost> host_;
  std::unique_ptr<content::WebContents> web_contents_;
  std::unique_ptr<wm::CompoundEventFilter> event_filter_;
  base::win::ScopedGDIObject<HICON> big_icon_;
  base::win::ScopedGDIObject<HICON> small_icon_;
  base::OnceClosure close_callback_;
  base::RepeatingClosure close_request_callback_;
  bool force_close_ = false;
  bool window_animating_ = false;
  bool animation_target_maximized_ = false;
  ULONGLONG animation_start_tick_ = 0;
  RECT animation_start_rect_ = {};
  RECT animation_target_rect_ = {};
  RECT restored_bounds_ = {};
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_WINDOW_H_
