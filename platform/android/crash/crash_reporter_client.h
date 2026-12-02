// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_CRASH_CRASH_REPORTER_CLIENT_H_
#define VELO_PLATFORM_ANDROID_CRASH_CRASH_REPORTER_CLIENT_H_

#include <string>

#include "components/crash/core/app/crash_reporter_client.h"

namespace velo {

// Crashpad configuration for SKTalk. Crash dumps are written to the app's
// private files directory and uploaded later by the Java crash uploader.
class VeloCrashReporterClient : public crash_reporter::CrashReporterClient {
 public:
  static VeloCrashReporterClient* Get();

  VeloCrashReporterClient(const VeloCrashReporterClient&) = delete;
  VeloCrashReporterClient& operator=(const VeloCrashReporterClient&) = delete;

  // crash_reporter::CrashReporterClient:
  base::FilePath GetReporterLogFilename() override;
  bool GetShouldDumpLargerDumps() override;
  bool GetCrashDumpLocation(base::FilePath* crash_dir) override;
  bool GetCrashMetricsLocation(base::FilePath* metrics_dir) override;
  void GetProductInfo(ProductInfo* product_info) override;
  bool IsRunningUnattended() override;
  bool GetCollectStatsConsent() override;
  bool GetCollectStatsInSample() override;
  bool ReportingIsEnforcedByPolicy(bool* breakpad_enabled) override;
  unsigned int GetCrashDumpPercentage() override;
  bool GetBrowserProcessType(std::string* ptype) override;
  bool ShouldWriteMinidumpToLog() override;
  void GetSanitizationInformation(const char* const** allowed_annotations,
                                  void** target_module,
                                  bool* sanitize_stacks) override;
  std::string GetUploadUrl() override;
  bool ShouldMonitorCrashHandlerExpensively() override;
  bool EnableBreakpadForProcess(const std::string& process_type) override;

  VeloCrashReporterClient();
  ~VeloCrashReporterClient() override;
};

// Initializes Crashpad for the current process. Safe to call once per process.
void InitializeVeloCrashpad(const std::string& process_type);

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_CRASH_CRASH_REPORTER_CLIENT_H_
