// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_VLOG_FORMATTER_H_
#define VELO_OBSERVABILITY_LOGGING_VLOG_FORMATTER_H_

#include <string>

#include "velo/observability/logging/log_record.h"

namespace velo::vlog {

// 把 LogRecord 格式化成一行文本（含换行符）：
//   [2026-11-13 12:30:01.123][I][pid,tid][file:line] message
std::string FormatLogRecord(const LogRecord& record);

}  // namespace velo::vlog

#endif  // VELO_OBSERVABILITY_LOGGING_VLOG_FORMATTER_H_
