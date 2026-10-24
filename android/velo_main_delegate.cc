// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/android/velo_main_delegate.h"

#include <tuple>
#include <utility>

#include "base/logging.h"
#include "content/public/browser/browser_main_runner.h"
#include "velo/android/velo_content_browser_client.h"

namespace velo {

VeloMainDelegate::VeloMainDelegate() = default;
VeloMainDelegate::~VeloMainDelegate() = default;

std::variant<int, content::MainFunctionParams> VeloMainDelegate::RunProcess(
    const std::string& process_type,
    content::MainFunctionParams main_function_params) {
  // Child processes run their own main loop via ContentMainRunner.
  if (!process_type.empty()) {
    return std::move(main_function_params);
  }

  LOG(INFO) << "[velo] VeloMainDelegate::RunProcess (browser)";

  // On Android the browser main loop is driven by the Android message loop, so
  // (like content_shell) create and initialize a BrowserMainRunner, then return
  // to the caller instead of running a nested BrowserMain().
  std::unique_ptr<content::BrowserMainRunner> main_runner =
      content::BrowserMainRunner::Create();
  int initialize_exit_code =
      main_runner->Initialize(std::move(main_function_params));
  DCHECK_LT(initialize_exit_code, 0)
      << "BrowserMainRunner::Initialize failed in VeloMainDelegate";
  std::ignore = main_runner.release();
  return 0;
}

content::ContentBrowserClient* VeloMainDelegate::CreateContentBrowserClient() {
  browser_client_ = std::make_unique<VeloContentBrowserClient>();
  return browser_client_.get();
}

}  // namespace velo
