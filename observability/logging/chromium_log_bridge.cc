// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/observability/logging/chromium_log_bridge.h"

#include <memory>
#include <string>

#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/process/process_handle.h"
#include "base/threading/platform_thread.h"
#include "base/time/time.h"
#include "velo/observability/logging/async_file_writer.h"
#include "velo/observability/logging/log_record.h"
#include "velo/observability/logging/velo_logger.h"

namespace velo {

namespace {

vlog::LogLevel ToVLogLevel(int severity) {
  using L = vlog::LogLevel;
  switch (severity) {
    case logging::LOGGING_VERBOSE:
      return L::kVerbose;
    case logging::LOGGING_WARNING:
      return L::kWarning;
    case logging::LOGGING_ERROR:
      return L::kError;
    case logging::LOGGING_FATAL:
      return L::kFatal;
    case logging::LOGGING_INFO:
    default:
      return L::kInfo;
  }
}

// 进程级单例，永远不析构，避免后台 writer 任务悬空。
base::NoDestructor<std::unique_ptr<vlog::AsyncFileWriter>> g_file_writer;

bool VeloLogMessageHandler(int severity,
                           const char* file,
                           int line,
                           size_t message_start,
                           const std::string& str) {
  vlog::LogRecord record;
  record.level = ToVLogLevel(severity);
  record.timestamp_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  record.pid = base::GetCurrentProcId();
  record.tid =
      base::PlatformThread::CurrentId().truncate_to_int32_for_display_only();
  record.file = file ? file : "";
  record.line = line;
  record.message = str.substr(message_start);
  while (!record.message.empty() &&
         (record.message.back() == '\n' || record.message.back() == '\r')) {
    record.message.pop_back();
  }

  vlog::VeloLogger::Get()->Log(record);
  // 返回 false：让 Chromium 默认链路继续把日志写到 logcat，实现双路输出。
  return false;
}

}  // namespace

void InitializeVLog(bool enable_file_logging) {
  if (enable_file_logging) {
    base::FilePath data_dir;
    if (base::PathService::Get(base::DIR_ANDROID_APP_DATA, &data_dir)) {
      base::FilePath log_dir =
          data_dir.Append("velo").Append("diagnostics").Append("logs");
      *g_file_writer =
          std::make_unique<vlog::AsyncFileWriter>(log_dir, "browser");
      vlog::VeloLogger::Get()->AddSink(g_file_writer->get());
    } else {
      LOG(WARNING) << "[velo] InitializeVLog: no app data dir, file logging "
                      "disabled";
    }
  }

  logging::SetLogMessageHandler(&VeloLogMessageHandler);
}

}  // namespace velo
