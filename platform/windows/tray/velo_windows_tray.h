// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_TRAY_VELO_WINDOWS_TRAY_H_
#define VELO_PLATFORM_WINDOWS_TRAY_VELO_WINDOWS_TRAY_H_

#include <windows.h>
#include <shellapi.h>

#include "base/functional/callback.h"
#include "base/win/scoped_gdi_object.h"

namespace velo::windows {

inline constexpr wchar_t kTrayWindowClassName[] = L"VeloTrayWindow";
inline constexpr UINT kTrayShowMainPanelCommand = 1;
inline constexpr UINT kTrayExitCommand = 2;

// Owns the Windows notification-area icon and its two-item context menu.
class VeloWindowsTray {
 public:
  VeloWindowsTray();
  VeloWindowsTray(const VeloWindowsTray&) = delete;
  VeloWindowsTray& operator=(const VeloWindowsTray&) = delete;
  ~VeloWindowsTray();

  bool Initialize(HWND owner_window,
                  base::RepeatingClosure on_show,
                  base::RepeatingClosure on_exit);
  void Shutdown();

 private:
  static constexpr UINT kTrayCallbackMessage = WM_APP + 101;

  static LRESULT CALLBACK WindowProc(HWND hwnd,
                                     UINT message,
                                     WPARAM w_param,
                                     LPARAM l_param);
  LRESULT HandleMessage(UINT message, WPARAM w_param, LPARAM l_param);
  void HandleTrayMessage(LPARAM l_param);
  void ShowContextMenu();

  HWND hwnd_ = nullptr;
  HWND owner_window_ = nullptr;
  base::win::ScopedGDIObject<HICON> icon_;
  NOTIFYICONDATAW icon_data_ = {};
  bool icon_added_ = false;
  UINT taskbar_created_message_ = 0;
  base::RepeatingClosure on_show_;
  base::RepeatingClosure on_exit_;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_TRAY_VELO_WINDOWS_TRAY_H_
