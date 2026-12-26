// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/velo_windows_browser_main_parts.h"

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
#include "base/strings/escape.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "velo/platform/windows/velo_windows_aura_context.h"
#include "velo/platform/windows/velo_windows_browser_context.h"
#include "velo/platform/windows/velo_windows_devtools.h"
#include "velo/platform/windows/velo_windows_paths.h"
#include "velo/platform/windows/velo_windows_window.h"

namespace velo::windows {

namespace {

constexpr char kWelcomeHtml[] = R"HTML(
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Velo</title>
<style>
  html, body { height: 100%; margin: 0; }
  body {
    display: flex; align-items: center; justify-content: center;
    font: 16px system-ui, "Segoe UI", sans-serif;
    background: linear-gradient(135deg, #1b2440, #31477d);
    color: #fff;
  }
  .card {
    padding: 36px 44px; border-radius: 18px;
    background: rgba(255,255,255,.1); box-shadow: 0 12px 40px rgba(0,0,0,.25);
    text-align: center;
  }
  h1 { margin: 0 0 10px; font-size: 34px; letter-spacing: .04em; }
  p { margin: 8px 0; opacity: .9; }
  code { opacity: .75; font-size: 13px; }
</style>
</head>
<body>
  <div class="card">
    <h1>Velo</h1>
    <p>Windows content shell is running.</p>
    <p id="ua"></p>
    <code id="time"></code>
  </div>
  <script>
    document.getElementById('ua').textContent = navigator.userAgent;
    document.getElementById('time').textContent = new Date().toString();
  </script>
</body>
</html>
)HTML";

GURL BuildWelcomeUrl() {
  std::string encoded = base::EscapeUrlEncodedData(kWelcomeHtml, false);
  return GURL("data:text/html;charset=utf-8," + encoded);
}

}  // namespace

VeloWindowsBrowserMainParts::VeloWindowsBrowserMainParts() = default;
VeloWindowsBrowserMainParts::~VeloWindowsBrowserMainParts() = default;

int VeloWindowsBrowserMainParts::PreMainMessageLoopRun() {
  LOG(INFO) << "[velo.windows] PreMainMessageLoopRun";

  browser_context_ =
      std::make_unique<VeloWindowsBrowserContext>(GetVeloChromiumDataDir());
  aura_context_ = std::make_unique<VeloWindowsAuraContext>();
  StartVeloDevToolsServer(browser_context_.get());
  CreateWindow();
  return 0;
}

void VeloWindowsBrowserMainParts::CreateWindow() {
  content::WebContents::CreateParams params(browser_context_.get());
  std::unique_ptr<content::WebContents> web_contents =
      content::WebContents::Create(params);

  window_ = std::make_unique<VeloWindowsWindow>(aura_context_.get(),
                                                std::move(web_contents));
  window_->SetTitle(u"Velo");
  window_->SetCloseCallback(base::BindOnce(
      &VeloWindowsBrowserMainParts::OnWindowClosed,
      weak_factory_.GetWeakPtr()));

  GURL url = BuildWelcomeUrl();
  if (url.is_valid()) {
    content::NavigationController::LoadURLParams load_params(url);
    window_->web_contents()->GetController().LoadURLWithParams(load_params);
  } else {
    LOG(ERROR) << "[velo.windows] Failed to build welcome URL";
  }
  window_->Show();
}

void VeloWindowsBrowserMainParts::WillRunMainMessageLoop(
    std::unique_ptr<base::RunLoop>& run_loop) {
  quit_closure_ = run_loop->QuitClosure();
}

void VeloWindowsBrowserMainParts::OnWindowClosed() {
  LOG(INFO) << "[velo.windows] Window closed";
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
  window_.reset();
  aura_context_.reset();
  browser_context_.reset();
}

}  // namespace velo::windows
