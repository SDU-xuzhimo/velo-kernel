// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/embedder/velo_windows_browser_main_parts.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/run_loop.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui_browser_interface_broker_registry.h"
#include "content/public/browser/webui_config_map.h"
#include "url/gurl.h"
#include "velo/platform/windows/mojom/velo_ui.mojom.h"
#include "velo/platform/windows/velo_windows_aura_context.h"
#include "velo/platform/windows/embedder/velo_windows_browser_context.h"
#include "velo/platform/windows/embedder/velo_windows_devtools.h"
#include "velo/platform/windows/embedder/velo_windows_paths.h"
#include "velo/platform/windows/velo_windows_window.h"
#include "velo/platform/windows/runtime/velo_windows_runtime_host.h"
#include "velo/platform/windows/tray/velo_windows_tray.h"
#include "velo/platform/windows/webui/velo_ui_controller.h"

namespace velo::windows {

namespace {

constexpr char kStartupUrl[] = "chrome://velo/";

}  // namespace

VeloWindowsBrowserMainParts::VeloWindowsBrowserMainParts() = default;
VeloWindowsBrowserMainParts::~VeloWindowsBrowserMainParts() = default;

int VeloWindowsBrowserMainParts::PreMainMessageLoopRun() {
  LOG(INFO) << "[velo.windows] PreMainMessageLoopRun";

  browser_context_ =
      std::make_unique<VeloWindowsBrowserContext>(GetVeloChromiumDataDir());

  runtime_host_ = std::make_unique<VeloWindowsRuntimeHost>(browser_context_.get());
  runtime_host_->Initialize();

  // 注册受信任 WebUI chrome://velo/ 及其 Mojo 接口。
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<VeloUIConfig>());
  content::WebUIBrowserInterfaceBrokerRegistry::GetTrustedRegistry()
      .ForWebUI<VeloUIController>()
      .Add<velo::mojom::VeloUi>();

  aura_context_ = std::make_unique<VeloWindowsAuraContext>();
  StartVeloDevToolsServer(browser_context_.get());
  CreateMainWindow();
  return 0;
}

void VeloWindowsBrowserMainParts::CreateMainWindow() {
  content::WebContents::CreateParams params(browser_context_.get());
  std::unique_ptr<content::WebContents> web_contents =
      content::WebContents::Create(params);

  window_ = std::make_unique<VeloWindowsWindow>(aura_context_.get(),
                                                std::move(web_contents));
  if (runtime_host_) {
    runtime_host_->set_owner_window(window_->GetNativeWindow());
  }
  window_->SetTitle(u"SKTalk");
  window_->SetCloseCallback(base::BindOnce(
      &VeloWindowsBrowserMainParts::OnWindowClosed,
      weak_factory_.GetWeakPtr()));
  window_->SetCloseRequestCallback(base::BindRepeating(
      &VeloWindowsBrowserMainParts::OnWindowCloseRequested,
      weak_factory_.GetWeakPtr()));

  GURL startup_url(kStartupUrl);
  content::NavigationController::LoadURLParams load_params(startup_url);
  window_->web_contents()->GetController().LoadURLWithParams(load_params);
  window_->Show();

  tray_ = std::make_unique<VeloWindowsTray>();
  if (!tray_->Initialize(
          window_->GetWindowHandle(),
          base::BindRepeating(&VeloWindowsBrowserMainParts::ShowMainWindow,
                              weak_factory_.GetWeakPtr()),
          base::BindRepeating(&VeloWindowsBrowserMainParts::QuitFromTray,
                              weak_factory_.GetWeakPtr()))) {
    LOG(WARNING) << "[velo.windows] failed to initialize tray icon";
  }
}

void VeloWindowsBrowserMainParts::OnWindowCloseRequested() {
  if (runtime_host_ &&
      runtime_host_->SendUiEvent("window.close_requested", "{}")) {
    return;
  }
  OnWindowClosed();
}

void VeloWindowsBrowserMainParts::ShowMainWindow() {
  if (window_) {
    window_->ShowFromTray();
  }
}

void VeloWindowsBrowserMainParts::QuitFromTray() {
  LOG(INFO) << "[velo.windows] Quit requested from tray";
  if (window_) {
    window_->Quit();
  } else {
    OnWindowClosed();
  }
}

void VeloWindowsBrowserMainParts::WillRunMainMessageLoop(
    std::unique_ptr<base::RunLoop>& run_loop) {
  quit_closure_ = run_loop->QuitClosure();
}

void VeloWindowsBrowserMainParts::OnWindowClosed() {
  LOG(INFO) << "[velo.windows] Window closed";
  if (tray_) {
    tray_->Shutdown();
    tray_.reset();
  }
  auto task_runner = content::GetUIThreadTaskRunner({});
  if (window_) {
    task_runner->DeleteSoon(FROM_HERE, std::move(window_));
  }
  task_runner->PostTask(
      FROM_HERE, base::BindOnce(&VeloWindowsBrowserMainParts::QuitMessageLoop,
                                weak_factory_.GetWeakPtr()));
}

void VeloWindowsBrowserMainParts::QuitMessageLoop() {
  if (quit_closure_) {
    std::move(quit_closure_).Run();
  }
}

void VeloWindowsBrowserMainParts::PostMainMessageLoopRun() {
  LOG(INFO) << "[velo.windows] PostMainMessageLoopRun";
  StopVeloDevToolsServer();
  if (tray_) {
    tray_->Shutdown();
    tray_.reset();
  }
  window_.reset();
  runtime_host_.reset();
  aura_context_.reset();
  browser_context_.reset();
}

}  // namespace velo::windows
