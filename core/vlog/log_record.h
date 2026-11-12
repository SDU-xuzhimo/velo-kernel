// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_VLOG_LOG_RECORD_H_
#define VELO_CORE_VLOG_LOG_RECORD_H_

#include <cstdint>
#include <string>

#include "base/process/process_handle.h"
#include "base/threading/platform_thread.h"
#include "velo/core/vlog/log_level.h"

namespace velo::vlog {

// 一条已格式化为独立字段的日志记录，供各 sink 使用。
struct LogRecord {
  LogRecord();

  LogLevel level = LogLevel::kInfo;
  int64_t timestamp_ms = 0;  // 自 Unix epoch 的毫秒时间戳。
  base::ProcessId pid = 0;
  base::PlatformThreadId tid;
  std::string file;  // 源码文件路径。
  int line = 0;
  std::string message;

  ~LogRecord();
};

}  // namespace velo::vlog

#endif  // VELO_CORE_VLOG_LOG_RECORD_H_
