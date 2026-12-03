// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/crash/crash_reporter_client.h"

#include <string>

#include "base/android/apk_info.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "components/crash/core/app/crashpad.h"
#include "third_party/crashpad/crashpad/client/crashpad_client.h"
#include "velo/platform/android/crash/crash_signal_log.h"

namespace velo {

namespace {

constexpr char kProductName[] = "SKTalk";

std::string ProductVersion() {
  const std::string& version = base::android::apk_info::package_version_name();
  return version.empty() ? "1.0alpha" : version;
}

base::FilePath CrashpadDir() {
  base::FilePath app_data;
  if (!base::PathService::Get(base::DIR_ANDROID_APP_DATA, &app_data)) {
    return base::FilePath();
  }
  return app_data.AppendASCII("crashpad");
}

}  // namespace

// static
VeloCrashReporterClient* VeloCrashReporterClient::Get() {
  static base::NoDestructor<VeloCrashReporterClient> client;
  return client.get();
}

VeloCrashReporterClient::VeloCrashReporterClient() = default;
VeloCrashReporterClient::~VeloCrashReporterClient() = default;

base::FilePath VeloCrashReporterClient::GetReporterLogFilename() {
  return base::FilePath();
}

bool VeloCrashReporterClient::GetShouldDumpLargerDumps() {
  return false;
}

bool VeloCrashReporterClient::GetCrashDumpLocation(base::FilePath* crash_dir) {
  base::FilePath dir = CrashpadDir();
  if (dir.empty()) {
    return false;
  }
  *crash_dir = dir;
  return true;
}

bool VeloCrashReporterClient::GetCrashMetricsLocation(
    base::FilePath* metrics_dir) {
  return GetCrashDumpLocation(metrics_dir);
}

void VeloCrashReporterClient::GetProductInfo(ProductInfo* product_info) {
  product_info->product_name = kProductName;
  product_info->version = ProductVersion();
  product_info->channel = "developer";
}

bool VeloCrashReporterClient::IsRunningUnattended() {
  return false;
}

bool VeloCrashReporterClient::GetCollectStatsConsent() {
  return true;
}

bool VeloCrashReporterClient::GetCollectStatsInSample() {
  return true;
}

bool VeloCrashReporterClient::ReportingIsEnforcedByPolicy(
    bool* breakpad_enabled) {
  return false;
}

unsigned int VeloCrashReporterClient::GetCrashDumpPercentage() {
  return 100;
}

bool VeloCrashReporterClient::GetBrowserProcessType(std::string* ptype) {
  return false;
}

bool VeloCrashReporterClient::ShouldWriteMinidumpToLog() {
  return false;
}

void VeloCrashReporterClient::GetSanitizationInformation(
    const char* const** allowed_annotations,
    void** target_module,
    bool* sanitize_stacks) {
  *allowed_annotations = nullptr;
  *target_module = nullptr;
  *sanitize_stacks = false;
}

std::string VeloCrashReporterClient::GetUploadUrl() {
  // Uploads are handled by the SKTalk server after the app restarts.
  return std::string();
}

bool VeloCrashReporterClient::ShouldMonitorCrashHandlerExpensively() {
  return false;
}

bool VeloCrashReporterClient::EnableBreakpadForProcess(
    const std::string& process_type) {
  return process_type.empty() || process_type == "renderer" ||
         process_type == "gpu-process" || process_type == "utility";
}

void InitializeVeloCrashpad(const std::string& process_type) {
  static bool initialized = false;
  if (initialized) {
    return;
  }
  initialized = true;

  crash_reporter::SetCrashReporterClient(VeloCrashReporterClient::Get());
  const bool browser_process = process_type.empty();

  if (!browser_process) {
    // Child processes use Crashpad's sandboxed handler.
    if (!crash_reporter::InitializeCrashpad(false, process_type)) {
      LOG(ERROR) << "[velo.crash] Crashpad child initialization failed; "
                    "process_type="
                 << process_type;
    }
    return;
  }

  // The Chromium helper wraps handler startup in a large amount of embedder
  // glue. Velo only needs the at-crash browser handler, so start it directly.
  // This also makes failures explicit in the log instead of silently leaving
  // the process without a crash handler.
  base::FilePath module_dir;
  if (!base::PathService::Get(base::DIR_MODULE, &module_dir)) {
    LOG(ERROR) << "[velo.crash] Cannot resolve native library directory";
    return;
  }
  const base::FilePath handler_path =
      module_dir.AppendASCII("libchrome_crashpad_handler.so");
  if (!base::PathExists(handler_path)) {
    LOG(ERROR) << "[velo.crash] Missing crashpad handler: "
               << handler_path.value();
    return;
  }

  base::FilePath database_path = CrashpadDir();
  if (database_path.empty()) {
    LOG(ERROR) << "[velo.crash] Cannot resolve crashpad database directory";
    return;
  }

  std::map<std::string, std::string> annotations;
  annotations["prod"] = kProductName;
  annotations["ver"] = ProductVersion();
  annotations["ptype"] = "browser";
  annotations["plat"] = "Android";

  bool started = crash_reporter::GetCrashpadClient().StartHandlerAtCrash(
      handler_path, database_path, database_path, std::string(), annotations,
      std::vector<std::string>());
  if (!started) {
    LOG(ERROR) << "[velo.crash] Crashpad handler failed to start";
    return;
  }

  InitializeCrashSignalLog();
  crashpad::CrashpadClient::SetFirstChanceExceptionHandler(
      &VeloCrashSignalHandler);
  LOG(INFO) << "[velo.crash] Crashpad initialized; process_type=browser "
            << "handler=" << handler_path.value()
            << " database=" << database_path.value();
}

}  // namespace velo
