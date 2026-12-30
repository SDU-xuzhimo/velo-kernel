// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <windows.h>

#include <utility>

#include "base/command_line.h"
#include "base/win/dark_mode_support.h"
#include "base/win/win_util.h"
#include "content/public/app/content_main.h"
#include "content/public/app/sandbox_helper_win.h"
#include "sandbox/win/src/sandbox_types.h"
#include "velo/platform/windows/embedder/velo_windows_main_delegate.h"
#include "velo/platform/windows/tray/velo_windows_tray.h"

namespace {

constexpr wchar_t kSingleInstanceMutexName[] =
    L"Local\\SKTalk-SingleInstance";

void ActivateExistingInstance() {
  HWND tray_window =
      FindWindowW(velo::windows::kTrayWindowClassName, nullptr);
  if (tray_window) {
    DWORD process_id = 0;
    GetWindowThreadProcessId(tray_window, &process_id);
    if (process_id != 0) {
      AllowSetForegroundWindow(process_id);
    }
    PostMessageW(tray_window, WM_COMMAND,
                 MAKEWPARAM(velo::windows::kTrayShowMainPanelCommand, 0), 0);
    return;
  }

  HWND main_window = FindWindowW(nullptr, L"SKTalk");
  if (main_window) {
    ShowWindow(main_window, IsIconic(main_window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(main_window);
  }
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int) {
  base::CommandLine::Init(0, nullptr);
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  const bool is_browser_process =
      command_line->GetSwitchValueASCII("type").empty();

  HANDLE instance_mutex = nullptr;
  if (is_browser_process) {
    instance_mutex = CreateMutexW(nullptr, TRUE, kSingleInstanceMutexName);
    if (instance_mutex) {
      if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(instance_mutex);
        ActivateExistingInstance();
        return 0;
      }
    } else if (GetLastError() == ERROR_ACCESS_DENIED) {
      ActivateExistingInstance();
      return 0;
    }
  }

  base::win::EnableHighDPISupport();
  base::win::PinUser32();
  base::win::AllowDarkModeForApp(true);

  sandbox::SandboxInterfaceInfo sandbox_info{};
  content::InitializeSandboxInfo(&sandbox_info);

  velo::windows::VeloWindowsMainDelegate delegate;
  content::ContentMainParams params(&delegate);
  params.instance = instance;
  params.sandbox_info = &sandbox_info;
  const int result = content::ContentMain(std::move(params));
  if (instance_mutex) {
    CloseHandle(instance_mutex);
  }
  return result;
}
