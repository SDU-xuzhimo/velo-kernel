// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/embedder/velo_windows_main_delegate.h"

#include <string>

#include "base/command_line.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/memory_mapped_file.h"
#include "base/i18n/rtl.h"
#include "base/logging.h"
#include "base/logging/logging_settings.h"
#include "base/path_service.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/content_browser_client.h"
#include "content/public/common/content_client.h"
#include "content/public/common/content_switches.h"
#include "ui/base/resource/resource_bundle.h"
#include "velo/core/chromium/content/content_client.h"
#include "velo/platform/windows/embedder/velo_windows_content_browser_client.h"
#include "velo/platform/windows/embedder/velo_windows_paths.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>
#endif

namespace velo::windows {

namespace {

std::string PickLocale(const std::string& system_locale) {
  if (base::StartsWith(system_locale, "zh-TW",
                       base::CompareCase::INSENSITIVE_ASCII) ||
      base::StartsWith(system_locale, "zh-HK",
                       base::CompareCase::INSENSITIVE_ASCII)) {
    return "zh-TW";
  }
  if (base::StartsWith(system_locale, "zh",
                       base::CompareCase::INSENSITIVE_ASCII)) {
    return "zh-CN";
  }
  return "en-US";
}

std::string GetSystemLocale() {
#if BUILDFLAG(IS_WIN)
  wchar_t locale_name[LOCALE_NAME_MAX_LENGTH] = {};
  if (::GetUserDefaultLocaleName(locale_name, LOCALE_NAME_MAX_LENGTH) > 0) {
    return base::WideToUTF8(locale_name);
  }
#endif
  return "en-US";
}

void InitializeLogging() {
  logging::LoggingSettings settings;
  const std::string process_type =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          switches::kProcessType);
  if (process_type.empty()) {
    EnsureVeloUserDataDirs();
    const base::FilePath log_path = GetVeloLogFilePath();
    if (!log_path.empty()) {
      settings.logging_dest = logging::LOG_TO_ALL;
      settings.log_file_path = log_path.value();
      settings.delete_old = logging::DELETE_OLD_LOG_FILE;
    } else {
      settings.logging_dest =
          logging::LOG_TO_STDERR | logging::LOG_TO_SYSTEM_DEBUG_LOG;
    }
  } else {
    settings.logging_dest =
        logging::LOG_TO_STDERR | logging::LOG_TO_SYSTEM_DEBUG_LOG;
  }
  logging::InitLogging(settings);
  logging::SetLogItems(/*enable_process_id=*/true, /*enable_thread_id=*/true,
                       /*enable_timestamp=*/true, /*enable_tickcount=*/false);
}

void InitializeResourceBundle() {
  const std::string locale = PickLocale(GetSystemLocale());

  base::FilePath assets_dir;
  CHECK(base::PathService::Get(base::DIR_ASSETS, &assets_dir))
      << "Unable to resolve DIR_ASSETS";

  const base::FilePath locale_path =
      assets_dir.Append(FILE_PATH_LITERAL("velo"))
          .Append(FILE_PATH_LITERAL("locales"))
          .AppendASCII(locale + ".pak");
  base::File locale_file(locale_path,
                         base::File::FLAG_OPEN | base::File::FLAG_READ);
  CHECK(locale_file.IsValid()) << "Missing locale pak: "
                               << locale_path.value();

  ui::ResourceBundle::InitSharedInstanceWithPakFileRegion(
      locale_file.Duplicate(), base::MemoryMappedFile::Region::kWholeFile);

  const base::FilePath data_pak =
      assets_dir.Append(FILE_PATH_LITERAL("velo.pak"));
  ui::ResourceBundle::GetSharedInstance().AddDataPackFromPath(
      data_pak, ui::k100Percent);

  base::i18n::SetICUDefaultLocale(locale);
  LOG(INFO) << "[velo.windows] locale=" << locale
            << " assets=" << assets_dir.value();
}

}  // namespace

VeloWindowsMainDelegate::VeloWindowsMainDelegate() = default;
VeloWindowsMainDelegate::~VeloWindowsMainDelegate() = default;

std::optional<int> VeloWindowsMainDelegate::BasicStartupComplete() {
  InitializeLogging();
  return std::nullopt;
}

void VeloWindowsMainDelegate::PreSandboxStartup() {
  InitializeResourceBundle();
}

content::ContentClient* VeloWindowsMainDelegate::CreateContentClient() {
  content_client_ = std::make_unique<VeloContentClient>();
  return content_client_.get();
}

content::ContentBrowserClient*
VeloWindowsMainDelegate::CreateContentBrowserClient() {
  content_browser_client_ =
      std::make_unique<VeloWindowsContentBrowserClient>();
  return content_browser_client_.get();
}

}  // namespace velo::windows
