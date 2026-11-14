// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_LOG_SINK_H_
#define VELO_OBSERVABILITY_LOGGING_LOG_SINK_H_

#include "velo/observability/logging/log_record.h"

namespace velo::vlog {

// 日志输出目标（logcat、文件等）。实现必须线程安全（可能被多线程调用）。
class LogSink {
 public:
  virtual ~LogSink() = default;
  virtual void OnRecord(const LogRecord& record) = 0;
};

}  // namespace velo::vlog

#endif  // VELO_OBSERVABILITY_LOGGING_LOG_SINK_H_
