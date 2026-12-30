// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/tray/velo_windows_tray.h"

#include <windows.h>

#include <algorithm>
#include <utility>

#include "base/logging.h"
#include "base/win/scoped_gdi_object.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPaint.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/core/SkRect.h"
#include "ui/gfx/win/icon_util.h"

namespace velo::windows {

namespace {

constexpr int kAppIconResourceId = 101;

base::win::ScopedGDIObject<HICON> CreateTrayIcon() {
  const int size = std::max(16, GetSystemMetrics(SM_CXSMICON));
  HICON resource_icon = static_cast<HICON>(LoadImageW(
      GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconResourceId),
      IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
  if (resource_icon) {
    return base::win::ScopedGDIObject<HICON>(resource_icon);
  }

  SkBitmap bitmap;
  bitmap.allocN32Pixels(size, size, true);
  SkCanvas canvas(bitmap);
  canvas.clear(SK_ColorTRANSPARENT);

  const float s = static_cast<float>(size);
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kFill_Style);

  // Rounded purple tile matching the in-app brand mark.
  paint.setColor(SkColorSetARGB(255, 0x5F, 0x52, 0xE8));
  canvas.drawRRect(
      SkRRect::MakeRectXY(SkRect::MakeWH(s, s), s * 0.27f, s * 0.27f),
      paint);

  // White chat bubble with a small tail.
  paint.setColor(SK_ColorWHITE);
  canvas.drawRRect(
      SkRRect::MakeRectXY(
          SkRect::MakeLTRB(s * 0.17f, s * 0.20f, s * 0.83f, s * 0.70f),
          s * 0.14f, s * 0.14f),
      paint);
  SkPathBuilder tail;
  tail.moveTo(s * 0.29f, s * 0.67f);
  tail.lineTo(s * 0.23f, s * 0.84f);
  tail.lineTo(s * 0.44f, s * 0.68f);
  tail.close();
  canvas.drawPath(tail.detach(), paint);

  // Three purple voice bars inside the bubble.
  paint.setColor(SkColorSetARGB(255, 0x4F, 0x5B, 0xD5));
  const float barRadius = s * 0.035f;
  canvas.drawRRect(
      SkRRect::MakeRectXY(
          SkRect::MakeLTRB(s * 0.32f, s * 0.43f, s * 0.39f, s * 0.59f),
          barRadius, barRadius),
      paint);
  canvas.drawRRect(
      SkRRect::MakeRectXY(
          SkRect::MakeLTRB(s * 0.45f, s * 0.34f, s * 0.52f, s * 0.59f),
          barRadius, barRadius),
      paint);
  canvas.drawRRect(
      SkRRect::MakeRectXY(
          SkRect::MakeLTRB(s * 0.58f, s * 0.40f, s * 0.65f, s * 0.59f),
          barRadius, barRadius),
      paint);

  return IconUtil::CreateHICONFromSkBitmapSizedTo(bitmap, size, size);
}

}  // namespace

VeloWindowsTray::VeloWindowsTray() = default;
VeloWindowsTray::~VeloWindowsTray() {
  Shutdown();
}

bool VeloWindowsTray::Initialize(HWND owner_window,
                                 base::RepeatingClosure on_show,
                                 base::RepeatingClosure on_exit) {
  if (hwnd_) {
    return true;
  }
  owner_window_ = owner_window;
  on_show_ = std::move(on_show);
  on_exit_ = std::move(on_exit);
  taskbar_created_message_ = RegisterWindowMessageW(L"TaskbarCreated");

  const HINSTANCE instance = GetModuleHandleW(nullptr);
  WNDCLASSEXW window_class = {};
  window_class.cbSize = sizeof(window_class);
  window_class.lpfnWndProc = &VeloWindowsTray::WindowProc;
  window_class.hInstance = instance;
  window_class.lpszClassName = kTrayWindowClassName;
  if (!RegisterClassExW(&window_class) &&
      GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    LOG(ERROR) << "[velo.windows] RegisterClassExW for tray failed";
    return false;
  }

  hwnd_ = CreateWindowExW(0, kTrayWindowClassName, L"", WS_OVERLAPPED, 0, 0,
                          0, 0, nullptr, nullptr, instance, this);
  if (!hwnd_) {
    LOG(ERROR) << "[velo.windows] CreateWindowExW for tray failed";
    return false;
  }

  icon_ = CreateTrayIcon();
  if (!icon_.is_valid()) {
    LOG(WARNING) << "[velo.windows] failed to create tray icon";
    icon_ = base::win::ScopedGDIObject<HICON>(
        LoadIconW(nullptr, IDI_APPLICATION));
  }

  icon_data_ = {};
  icon_data_.cbSize = sizeof(icon_data_);
  icon_data_.hWnd = hwnd_;
  icon_data_.uID = 1;
  icon_data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  icon_data_.uCallbackMessage = kTrayCallbackMessage;
  icon_data_.hIcon = icon_.get();
  wcscpy_s(icon_data_.szTip, L"SKTalk");
  icon_added_ = Shell_NotifyIconW(NIM_ADD, &icon_data_) != FALSE;
  if (!icon_added_) {
    LOG(WARNING) << "[velo.windows] Shell_NotifyIcon NIM_ADD failed";
  }
  return icon_added_;
}

void VeloWindowsTray::Shutdown() {
  if (icon_added_ && hwnd_) {
    Shell_NotifyIconW(NIM_DELETE, &icon_data_);
    icon_added_ = false;
  }
  if (hwnd_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  icon_.reset();
  owner_window_ = nullptr;
  on_show_.Reset();
  on_exit_.Reset();
}

LRESULT CALLBACK VeloWindowsTray::WindowProc(HWND hwnd,
                                             UINT message,
                                             WPARAM w_param,
                                             LPARAM l_param) {
  if (message == WM_NCCREATE) {
    auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(l_param);
    auto* tray = static_cast<VeloWindowsTray*>(create_struct->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(tray));
    tray->hwnd_ = hwnd;
    return TRUE;
  }
  auto* tray = reinterpret_cast<VeloWindowsTray*>(
      GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (tray) {
    return tray->HandleMessage(message, w_param, l_param);
  }
  return DefWindowProcW(hwnd, message, w_param, l_param);
}

LRESULT VeloWindowsTray::HandleMessage(UINT message,
                                       WPARAM w_param,
                                       LPARAM l_param) {
  if (taskbar_created_message_ && message == taskbar_created_message_) {
    if (hwnd_ && !icon_added_) {
      icon_added_ = Shell_NotifyIconW(NIM_ADD, &icon_data_) != FALSE;
    }
    return 0;
  }
  switch (message) {
    case kTrayCallbackMessage:
      HandleTrayMessage(l_param);
      return 0;
    case WM_COMMAND:
      if (LOWORD(w_param) == kTrayShowMainPanelCommand && on_show_) {
        on_show_.Run();
      } else if (LOWORD(w_param) == kTrayExitCommand && on_exit_) {
        on_exit_.Run();
      }
      return 0;
    default:
      return DefWindowProcW(hwnd_, message, w_param, l_param);
  }
}

void VeloWindowsTray::HandleTrayMessage(LPARAM l_param) {
  switch (LOWORD(l_param)) {
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
      if (on_show_) {
        on_show_.Run();
      }
      break;
    case WM_RBUTTONUP:
    case WM_CONTEXTMENU:
      ShowContextMenu();
      break;
    default:
      break;
  }
}

void VeloWindowsTray::ShowContextMenu() {
  HMENU menu = CreatePopupMenu();
  if (!menu) {
    return;
  }
  AppendMenuW(menu, MF_STRING, kTrayShowMainPanelCommand, L"显示主面板");
  AppendMenuW(menu, MF_STRING, kTrayExitCommand, L"退出");

  POINT cursor = {};
  GetCursorPos(&cursor);
  if (owner_window_ && IsWindowVisible(owner_window_)) {
    SetForegroundWindow(owner_window_);
  } else if (hwnd_) {
    SetForegroundWindow(hwnd_);
  }
  const UINT command = TrackPopupMenuEx(
      menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, cursor.x,
      cursor.y, hwnd_, nullptr);
  DestroyMenu(menu);
  if (hwnd_) {
    PostMessageW(hwnd_, WM_NULL, 0, 0);
  }
  if (command == kTrayShowMainPanelCommand && on_show_) {
    on_show_.Run();
  } else if (command == kTrayExitCommand && on_exit_) {
    on_exit_.Run();
  }
}

}  // namespace velo::windows
