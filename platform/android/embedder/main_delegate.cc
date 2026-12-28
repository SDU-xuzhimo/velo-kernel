// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/embedder/main_delegate.h"

#include <tuple>
#include <utility>

#include "base/android/apk_assets.h"
#include "base/android/locale_utils.h"
#include "base/check.h"
#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/memory_mapped_file.h"
#include "base/i18n/rtl.h"
#include "base/logging.h"
#include "base/strings/string_util.h"
#include "content/public/browser/browser_main_runner.h"
#include "content/public/common/content_switches.h"
#include "ui/base/layout.h"
#include "ui/base/resource/resource_bundle.h"
#include "velo/observability/logging/chromium_log_bridge.h"
#include "velo/platform/android/crash/crash_reporter_client.h"
#include "velo/platform/android/embedder/content_browser_client.h"
#include "velo/core/chromium/content/content_client.h"

namespace velo {

namespace {

// 选择要加载的 locale pak。目前只打包 en-US / zh-CN / zh-TW，
// 其它语言一律回退到 en-US，保证缺失时也不会崩溃。
// 注意：这里不能用 l10n_util::GetApplicationLocale()——它会访问
// PathService/DIR_ANDROID_APP_DATA，可能触发子进程的 PathUtils 断言。
std::string PickLocale(const std::string& device_locale) {
  if (base::StartsWith(device_locale, "zh-TW",
                       base::CompareCase::INSENSITIVE_ASCII) ||
      base::StartsWith(device_locale, "zh-HK",
                       base::CompareCase::INSENSITIVE_ASCII)) {
    return "zh-TW";
  }
  if (base::StartsWith(device_locale, "zh",
                       base::CompareCase::INSENSITIVE_ASCII)) {
    return "zh-CN";
  }
  return "en-US";
}

}  // namespace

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
  // 让 embedder_support::GetUserAgent() 输出移动版 UA（含 "Mobile"）。
  base::CommandLine::ForCurrentProcess()->AppendSwitch("use-mobile-user-agent");

  // 只在浏览器进程装日志系统（logcat + 文件双路）；子进程仍走默认 logcat。
  const bool is_browser = base::CommandLine::ForCurrentProcess()
                              ->GetSwitchValueASCII(switches::kProcessType)
                              .empty();
  if (is_browser) {
    InitializeVLog(/*enable_file_logging=*/true);
  }

  // 每个进程都初始化 Crashpad：browser 进程启动 handler，子进程连接继承的
  // handler。Java 层在下次启动时扫描 minidump 并上传。
  const std::string process_type =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          switches::kProcessType);
  InitializeVeloCrashpad(process_type);

  InitializeResourceBundle();
}

// static
void VeloMainDelegate::InitializeResourceBundle() {
  const std::string device_locale = base::android::GetDefaultLocaleString();
  const std::string locale = PickLocale(device_locale);

  // 1) locale pak：所有本地化字符串（blink/ui/ax/components...）。
  //    它会被 ResourceBundle 当作 locale 字符串包。
  const std::string locale_asset = "assets/velo-locales/" + locale + ".pak";
  base::MemoryMappedFile::Region locale_region;
  int locale_fd = base::android::OpenApkAsset(locale_asset, &locale_region);
  LOG(INFO) << "[velo.chromium] InitializeResourceBundle type="
            << base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                   switches::kProcessType)
            << " device_locale=" << device_locale << " locale=" << locale
            << " fd=" << locale_fd;
  CHECK_GE(locale_fd, 0) << "missing " << locale_asset;
  base::File locale_file(locale_fd);
  ui::ResourceBundle::InitSharedInstanceWithPakFileRegion(
      locale_file.Duplicate(), locale_region);

  // 2) 数据 pak：Blink 的 UA 样式表（html.css）、图片、HTML 等
  //    非字符串资源。没有它 UA 样式表为空，页面会布局错乱。
  base::MemoryMappedFile::Region pak_region;
  int pak_fd = base::android::OpenApkAsset("assets/velo.pak", &pak_region);
  CHECK_GE(pak_fd, 0) << "assets/velo.pak is missing from the APK";
  base::File android_pak_file(pak_fd);
  ui::ResourceBundle::GetSharedInstance().AddDataPackFromFileRegion(
      std::move(android_pak_file), pak_region, ui::k100Percent);

  base::i18n::SetICUDefaultLocale(locale);
}

}  // namespace velo
