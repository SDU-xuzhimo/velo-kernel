// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/android/velo_main_delegate.h"

#include <tuple>
#include <utility>

#include "base/android/apk_assets.h"
#include "base/check.h"
#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/memory_mapped_file.h"
#include "base/logging.h"
#include "content/public/browser/browser_main_runner.h"
#include "content/public/common/content_switches.h"
#include "ui/base/layout.h"
#include "ui/base/resource/resource_bundle.h"
#include "velo/android/velo_content_browser_client.h"
#include "velo/android/velo_content_client.h"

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

  LOG(INFO) << "[velo.chromium] VeloMainDelegate::RunProcess (browser)";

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

content::ContentClient* VeloMainDelegate::CreateContentClient() {
  content_client_ = std::make_unique<VeloContentClient>();
  return content_client_.get();
}

content::ContentBrowserClient* VeloMainDelegate::CreateContentBrowserClient() {
  browser_client_ = std::make_unique<VeloContentBrowserClient>();
  return browser_client_.get();
}

void VeloMainDelegate::PreSandboxStartup() {
  InitializeResourceBundle();
}

// static
void VeloMainDelegate::InitializeResourceBundle() {
  // Load the merged pak that carries Blink's UA stylesheet (html.css) plus
  // content/net/ui resources. Without it the UA stylesheet is empty and pages
  // lay out incorrectly (e.g. <div> becomes display:inline).
  base::MemoryMappedFile::Region pak_region;
  int pak_fd = base::android::OpenApkAsset("assets/velo.pak", &pak_region);
  LOG(INFO) << "[velo.chromium] InitializeResourceBundle type="
            << base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                   switches::kProcessType)
            << " fd=" << pak_fd;
  CHECK_GE(pak_fd, 0) << "assets/velo.pak is missing from the APK";
  base::File android_pak_file(pak_fd);
  ui::ResourceBundle::InitSharedInstanceWithPakFileRegion(
      android_pak_file.Duplicate(), pak_region);
  ui::ResourceBundle::GetSharedInstance().AddDataPackFromFileRegion(
      std::move(android_pak_file), pak_region, ui::k100Percent);
}

}  // namespace velo
