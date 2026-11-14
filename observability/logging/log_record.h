// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_LOG_RECORD_H_
#define VELO_OBSERVABILITY_LOGGING_LOG_RECORD_H_

#include <cstdint>
#include <string>

#include "base/process/process_handle.h"
#include "velo/observability/logging/log_level.h"

namespace velo::vlog {

// 一条已格式化为独立字段的日志记录，供各 sink 使用。
struct LogRecord {
  LogRecord();

  LogLevel level = LogLevel::kInfo;
  int64_t timestamp_ms = 0;  // 自 Unix epoch 的毫秒时间戳。
  base::ProcessId pid = 0;
  int32_t tid = 0;  // 仅用于展示。
  std::string file;  // 源码文件路径（native）。
  int line = 0;
  // Java 侧模块名。非空时格式化用 [module]，否则用 [file:line]。
  std::string module;
  std::string message;

  ~LogRecord();
};

}  // namespace velo::vlog

#endif  // VELO_OBSERVABILITY_LOGGING_LOG_RECORD_H_
