// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/observability/logging/velo_logger.h"

#include "base/no_destructor.h"
#include "base/synchronization/lock.h"

namespace velo::vlog {

VeloLogger::VeloLogger() = default;
VeloLogger::~VeloLogger() = default;

// static
VeloLogger* VeloLogger::Get() {
  static base::NoDestructor<VeloLogger> logger;
  return logger.get();
}

void VeloLogger::SetMinLevel(LogLevel level) {
  base::AutoLock lock(lock_);
  min_level_ = level;
}

void VeloLogger::AddSink(LogSink* sink) {
  base::AutoLock lock(lock_);
  sinks_.push_back(sink);
}

void VeloLogger::Log(const LogRecord& record) {
  base::AutoLock lock(lock_);
  if (record.level < min_level_) {
    return;
  }
  for (LogSink* sink : sinks_) {
    sink->OnRecord(record);
  }
}

}  // namespace velo::vlog
