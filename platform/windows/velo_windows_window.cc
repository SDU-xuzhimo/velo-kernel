// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/velo_windows_window.h"

#include <windows.h>
#include <windowsx.h>

#include <commctrl.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "content/public/browser/web_contents.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/aura/window_tree_host_platform.h"
#include "ui/base/win/hwnd_metrics.h"
#include "ui/platform_window/platform_window.h"
#include "ui/wm/core/compound_event_filter.h"

namespace velo::windows {

namespace {

constexpr UINT_PTR kWindowSubclassId = 1;
constexpr UINT_PTR kWindowAnimationTimerId = 2;
constexpr UINT kAnimationFrameMs = 15;
constexpr ULONGLONG kAnimationDurationMs = 240;
constexpr int kAppIconResourceId = 101;

HICON LoadAppIcon(int width, int height) {
  return static_cast<HICON>(LoadImageW(
      GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconResourceId),
      IMAGE_ICON, width, height, LR_DEFAULTCOLOR));
}

int GetResizeBorderThickness(HWND hwnd) {
  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (monitor) {
    return ui::GetResizableFrameThicknessFromMonitorInPixels(
        monitor, /*has_caption=*/false);
  }
  return GetSystemMetrics(SM_CXSIZEFRAME) +
         GetSystemMetrics(SM_CXPADDEDBORDER);
}

RECT GetWorkAreaRect(HWND hwnd) {
  HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO monitor_info = {};
  monitor_info.cbSize = sizeof(monitor_info);
  if (monitor && GetMonitorInfoW(monitor, &monitor_info)) {
    return monitor_info.rcWork;
  }
  RECT work_area = {};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0);
  return work_area;
}

RECT GetClientRectOnScreen(HWND hwnd) {
  RECT client_rect = {};
  GetClientRect(hwnd, &client_rect);
  POINT origin = {0, 0};
  ClientToScreen(hwnd, &origin);
  return {origin.x, origin.y, origin.x + client_rect.right - client_rect.left,
          origin.y + client_rect.bottom - client_rect.top};
}

double EaseInOutCubic(double t) {
  return t < 0.5 ? 4.0 * t * t * t
                 : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
}

}  // namespace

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
  SetupCustomFrame();
}

VeloWindowsWindow::~VeloWindowsWindow() {
  if (host_) {
    HWND hwnd = GetHwnd();
    if (hwnd && IsWindow(hwnd)) {
      KillTimer(hwnd, kWindowAnimationTimerId);
      RemoveWindowSubclass(hwnd, &VeloWindowsWindow::SubclassProc,
                           kWindowSubclassId);
    }
    aura::WindowTreeHost* window_tree_host = host_->window_tree_host();
    window_tree_host->RemoveObserver(this);
    aura::Window* root_window = window_tree_host->window()->GetRootWindow();
    if (root_window && event_filter_) {
      root_window->RemovePreTargetHandler(event_filter_.get());
    }
  }
}

HWND VeloWindowsWindow::GetHwnd() const {
  if (!host_) {
    return nullptr;
  }
  return host_->window_tree_host()->GetAcceleratedWidget();
}

void VeloWindowsWindow::SetupCustomFrame() {
  HWND hwnd = GetHwnd();
  if (!hwnd) {
    return;
  }

  RECT client_rect = {};
  GetClientRect(hwnd, &client_rect);
  POINT client_origin = {0, 0};
  ClientToScreen(hwnd, &client_origin);

  LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
  style &= ~static_cast<LONG_PTR>(WS_CAPTION);
  SetWindowLongPtr(hwnd, GWL_STYLE, style);

  SetWindowSubclass(hwnd, &VeloWindowsWindow::SubclassProc, kWindowSubclassId,
                    reinterpret_cast<DWORD_PTR>(this));

  big_icon_.reset(LoadAppIcon(GetSystemMetrics(SM_CXICON),
                              GetSystemMetrics(SM_CYICON)));
  small_icon_.reset(LoadAppIcon(GetSystemMetrics(SM_CXSMICON),
                                GetSystemMetrics(SM_CYSMICON)));
  if (big_icon_.is_valid()) {
    SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                 reinterpret_cast<LPARAM>(big_icon_.get()));
  }
  if (small_icon_.is_valid()) {
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                 reinterpret_cast<LPARAM>(small_icon_.get()));
  }

  const MARGINS margins = {0, 0, 0, 1};
  DwmExtendFrameIntoClientArea(hwnd, &margins);
#if defined(DWMWA_WINDOW_CORNER_PREFERENCE)
  const DWM_WINDOW_CORNER_PREFERENCE corner_preference = DWMWCP_ROUND;
  DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE,
                        &corner_preference, sizeof(corner_preference));
#endif

  // The window was created with a standard caption, so its outer bounds are
  // larger than the desired client area. Keep the client area in place after
  // switching to the custom frame.
  SetWindowPos(hwnd, nullptr, client_origin.x, client_origin.y,
               client_rect.right - client_rect.left,
               client_rect.bottom - client_rect.top,
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  GetWindowRect(hwnd, &restored_bounds_);
}

LRESULT CALLBACK VeloWindowsWindow::SubclassProc(HWND hwnd,
                                                 UINT message,
                                                 WPARAM w_param,
                                                 LPARAM l_param,
                                                 UINT_PTR subclass_id,
                                                 DWORD_PTR ref_data) {
  auto* window = reinterpret_cast<VeloWindowsWindow*>(ref_data);
  switch (message) {
    case WM_TIMER:
      if (window && w_param == kWindowAnimationTimerId) {
        window->AdvanceWindowAnimation(hwnd);
        return 0;
      }
      break;
    case WM_SYSCOMMAND: {
      const UINT command = w_param & 0xFFF0;
      if (window && command == SC_MAXIMIZE && !IsZoomed(hwnd) &&
          !window->window_animating_) {
        window->StartMaximizeAnimation(hwnd);
        return 0;
      }
      if (window && command == SC_RESTORE && IsZoomed(hwnd) &&
          !window->window_animating_) {
        window->StartRestoreAnimation(hwnd);
        return 0;
      }
      break;
    }
    case WM_NCCALCSIZE:
      if (w_param) {
        auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(l_param);
        RECT* rect = &params->rgrc[0];
        if (IsZoomed(hwnd)) {
          HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL);
          if (!monitor) {
            monitor = MonitorFromRect(rect, MONITOR_DEFAULTTONULL);
          }
          MONITORINFO monitor_info = {};
          monitor_info.cbSize = sizeof(monitor_info);
          if (monitor && GetMonitorInfoW(monitor, &monitor_info)) {
            *rect = monitor_info.rcWork;
          }
        }
        return 0;
      }
      break;
    case WM_NCHITTEST: {
      if (IsZoomed(hwnd)) {
        return HTCLIENT;
      }
      const POINT point = {GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param)};
      RECT window_rect = {};
      if (!GetWindowRect(hwnd, &window_rect)) {
        break;
      }
      const int border = GetResizeBorderThickness(hwnd);
      const bool left =
          point.x >= window_rect.left && point.x < window_rect.left + border;
      const bool right =
          point.x <= window_rect.right && point.x > window_rect.right - border;
      const bool top =
          point.y >= window_rect.top && point.y < window_rect.top + border;
      const bool bottom =
          point.y <= window_rect.bottom && point.y > window_rect.bottom - border;
      if (top && left) {
        return HTTOPLEFT;
      }
      if (top && right) {
        return HTTOPRIGHT;
      }
      if (bottom && left) {
        return HTBOTTOMLEFT;
      }
      if (bottom && right) {
        return HTBOTTOMRIGHT;
      }
      if (left) {
        return HTLEFT;
      }
      if (right) {
        return HTRIGHT;
      }
      if (top) {
        return HTTOP;
      }
      if (bottom) {
        return HTBOTTOM;
      }
      return HTCLIENT;
    }
    case WM_NCDESTROY:
      if (window) {
        window->window_animating_ = false;
      }
      KillTimer(hwnd, kWindowAnimationTimerId);
      RemoveWindowSubclass(hwnd, &VeloWindowsWindow::SubclassProc,
                           subclass_id);
      break;
    default:
      break;
  }
  return DefSubclassProc(hwnd, message, w_param, l_param);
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

void VeloWindowsWindow::SetCloseRequestCallback(
    base::RepeatingClosure on_close_request) {
  close_request_callback_ = std::move(on_close_request);
}

void VeloWindowsWindow::Minimize() {
  HWND hwnd = GetHwnd();
  if (!hwnd) {
    return;
  }
  if (window_animating_) {
    CancelWindowAnimation(hwnd);
  }
  ShowWindow(hwnd, SW_MINIMIZE);
}

bool VeloWindowsWindow::ToggleMaximize() {
  HWND hwnd = GetHwnd();
  if (!hwnd) {
    return false;
  }
  if (window_animating_) {
    return animation_target_maximized_;
  }
  if (IsZoomed(hwnd)) {
    StartRestoreAnimation(hwnd);
    return false;
  }
  StartMaximizeAnimation(hwnd);
  return true;
}

void VeloWindowsWindow::StartMaximizeAnimation(HWND hwnd) {
  RECT current_rect = {};
  if (!GetWindowRect(hwnd, &current_rect)) {
    return;
  }
  restored_bounds_ = current_rect;
  animation_start_rect_ = current_rect;
  animation_target_rect_ = GetWorkAreaRect(hwnd);
  animation_target_maximized_ = true;
  animation_start_tick_ = GetTickCount64();
  window_animating_ = true;
  SetTimer(hwnd, kWindowAnimationTimerId, kAnimationFrameMs, nullptr);
}

void VeloWindowsWindow::StartRestoreAnimation(HWND hwnd) {
  RECT target_rect = restored_bounds_;
  if (target_rect.right <= target_rect.left ||
      target_rect.bottom <= target_rect.top) {
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (GetWindowPlacement(hwnd, &placement)) {
      target_rect = placement.rcNormalPosition;
    }
  }
  if (target_rect.right <= target_rect.left ||
      target_rect.bottom <= target_rect.top) {
    target_rect = GetWorkAreaRect(hwnd);
  }

  const RECT start_rect = GetClientRectOnScreen(hwnd);

  // Leave the maximized state at the current visual bounds so the restore
  // animation starts without a jump.
  WINDOWPLACEMENT placement = {};
  placement.length = sizeof(placement);
  if (GetWindowPlacement(hwnd, &placement)) {
    placement.flags = 0;
    placement.showCmd = SW_SHOWNORMAL;
    placement.rcNormalPosition = start_rect;
    SetWindowPlacement(hwnd, &placement);
  } else {
    ShowWindow(hwnd, SW_RESTORE);
  }
  SetWindowPos(hwnd, nullptr, start_rect.left, start_rect.top,
               start_rect.right - start_rect.left,
               start_rect.bottom - start_rect.top,
               SWP_NOZORDER | SWP_NOACTIVATE);

  animation_start_rect_ = start_rect;
  animation_target_rect_ = target_rect;
  animation_target_maximized_ = false;
  animation_start_tick_ = GetTickCount64();
  window_animating_ = true;
  SetTimer(hwnd, kWindowAnimationTimerId, kAnimationFrameMs, nullptr);
}

void VeloWindowsWindow::AdvanceWindowAnimation(HWND hwnd) {
  if (!window_animating_) {
    KillTimer(hwnd, kWindowAnimationTimerId);
    return;
  }

  const ULONGLONG elapsed = GetTickCount64() - animation_start_tick_;
  const double progress = std::clamp(
      static_cast<double>(elapsed) / static_cast<double>(kAnimationDurationMs),
      0.0, 1.0);
  const double eased = EaseInOutCubic(progress);

  auto interpolate = [eased](int start, int target) {
    return static_cast<int>(
        std::lround(start + (target - start) * eased));
  };
  RECT frame = {
      interpolate(animation_start_rect_.left, animation_target_rect_.left),
      interpolate(animation_start_rect_.top, animation_target_rect_.top),
      interpolate(animation_start_rect_.right, animation_target_rect_.right),
      interpolate(animation_start_rect_.bottom, animation_target_rect_.bottom)};
  if (frame.right <= frame.left) {
    frame.right = frame.left + 1;
  }
  if (frame.bottom <= frame.top) {
    frame.bottom = frame.top + 1;
  }
  SetWindowPos(hwnd, nullptr, frame.left, frame.top,
               frame.right - frame.left, frame.bottom - frame.top,
               SWP_NOZORDER | SWP_NOACTIVATE);

  if (progress < 1.0) {
    return;
  }

  KillTimer(hwnd, kWindowAnimationTimerId);
  window_animating_ = false;
  if (animation_target_maximized_) {
    EnterMaximizedState(hwnd);
  } else {
    SetWindowPos(hwnd, nullptr, animation_target_rect_.left,
                 animation_target_rect_.top,
                 animation_target_rect_.right - animation_target_rect_.left,
                 animation_target_rect_.bottom - animation_target_rect_.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

void VeloWindowsWindow::CancelWindowAnimation(HWND hwnd) {
  if (!window_animating_) {
    return;
  }
  KillTimer(hwnd, kWindowAnimationTimerId);
  window_animating_ = false;
  if (animation_target_maximized_ && !IsZoomed(hwnd)) {
    EnterMaximizedState(hwnd);
  }
}

void VeloWindowsWindow::EnterMaximizedState(HWND hwnd) {
  ShowWindow(hwnd, SW_MAXIMIZE);
  if (!IsZoomed(hwnd)) {
    return;
  }
  // ShowWindow captures the current (animated) bounds as the restored rect.
  // Restore the original normal bounds while staying maximized so later
  // restore/drag operations return to the pre-maximize position.
  WINDOWPLACEMENT placement = {};
  placement.length = sizeof(placement);
  if (GetWindowPlacement(hwnd, &placement)) {
    placement.flags = 0;
    placement.showCmd = SW_SHOWMAXIMIZED;
    placement.rcNormalPosition = restored_bounds_;
    SetWindowPlacement(hwnd, &placement);
  }
}

void VeloWindowsWindow::Close() {
  HWND hwnd = GetHwnd();
  if (hwnd) {
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
  }
}

void VeloWindowsWindow::Quit() {
  force_close_ = true;
  Close();
}

HWND VeloWindowsWindow::GetWindowHandle() const {
  return GetHwnd();
}

void VeloWindowsWindow::HideToTray() {
  HWND hwnd = GetHwnd();
  if (!hwnd) {
    return;
  }
  if (window_animating_) {
    CancelWindowAnimation(hwnd);
  }
  ShowWindow(hwnd, SW_HIDE);
}

void VeloWindowsWindow::ShowFromTray() {
  HWND hwnd = GetHwnd();
  if (!hwnd) {
    return;
  }
  if (IsIconic(hwnd)) {
    ShowWindow(hwnd, SW_RESTORE);
  } else {
    ShowWindow(hwnd, SW_SHOW);
  }
  SetForegroundWindow(hwnd);
  BringWindowToTop(hwnd);
}

void VeloWindowsWindow::StartDrag() {
  HWND hwnd = GetHwnd();
  if (!hwnd) {
    return;
  }
  if (window_animating_) {
    CancelWindowAnimation(hwnd);
  }

  if (IsZoomed(hwnd)) {
    POINT cursor = {};
    GetCursorPos(&cursor);
    RECT window_rect = {};
    GetWindowRect(hwnd, &window_rect);
    const int window_width = window_rect.right - window_rect.left;
    const double ratio =
        window_width > 0
            ? static_cast<double>(cursor.x - window_rect.left) / window_width
            : 0.5;
    ShowWindow(hwnd, SW_RESTORE);
    RECT restored_rect = {};
    if (GetWindowRect(hwnd, &restored_rect)) {
      const int restored_width = restored_rect.right - restored_rect.left;
      const int x = cursor.x -
                    static_cast<int>(restored_width *
                                     std::clamp(ratio, 0.0, 1.0));
      const int y = cursor.y - 16;
      SetWindowPos(hwnd, nullptr, x, y, 0, 0,
                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }

  SetForegroundWindow(hwnd);
  ReleaseCapture();
  SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
}

bool VeloWindowsWindow::IsMaximizedWindow() const {
  if (window_animating_) {
    return animation_target_maximized_;
  }
  HWND hwnd = GetHwnd();
  return hwnd && IsZoomed(hwnd) != FALSE;
}

void VeloWindowsWindow::OnHostCloseRequested(aura::WindowTreeHost* host) {
  if (force_close_) {
    if (close_callback_) {
      std::move(close_callback_).Run();
    }
    return;
  }
  if (close_request_callback_) {
    close_request_callback_.Run();
  }
}

}  // namespace velo::windows
