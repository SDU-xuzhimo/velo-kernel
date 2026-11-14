// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_VELO_LOGGER_H_
#define VELO_OBSERVABILITY_LOGGING_VELO_LOGGER_H_

#include <vector>

#include "base/no_destructor.h"
#include "base/synchronization/lock.h"
#include "velo/observability/logging/log_level.h"
#include "velo/observability/logging/log_record.h"
#include "velo/observability/logging/log_sink.h"

namespace velo::vlog {

// 进程内日志中心：持有多个 sink，按级别过滤，线程安全。
// sink 由调用方管理生命周期（通常是进程级单例，比 logger 活得久）。
class VeloLogger {
 public:
  static VeloLogger* Get();

  void SetMinLevel(LogLevel level);
  void AddSink(LogSink* sink);
  void Log(const LogRecord& record);

 private:
  friend base::NoDestructor<VeloLogger>;
  VeloLogger();
  ~VeloLogger();
  VeloLogger(const VeloLogger&) = delete;
  VeloLogger& operator=(const VeloLogger&) = delete;

  base::Lock lock_;
  LogLevel min_level_ = LogLevel::kInfo;
  std::vector<LogSink*> sinks_;
};

}  // namespace velo::vlog

#endif  // VELO_OBSERVABILITY_LOGGING_VELO_LOGGER_H_
