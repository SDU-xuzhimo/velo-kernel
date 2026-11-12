// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/vlog/vlog_formatter.h"

#include <cinttypes>

#include "base/files/file_path.h"
#include "base/strings/stringprintf.h"
#include "base/time/time.h"
#include "velo/core/vlog/log_level.h"

namespace velo::vlog {

std::string FormatLogRecord(const LogRecord& record) {
  base::Time time =
      base::Time::FromMillisecondsSinceUnixEpoch(record.timestamp_ms);
  base::Time::Exploded exploded;
  time.LocalExplode(&exploded);

  const std::string file_name =
      base::FilePath::FromUTF8Unsafe(record.file).BaseName().value();

  return base::StringPrintf(
      "[%04d-%02d-%02d %02d:%02d:%02d.%03d][%c][%d,%" PRId64 "][%s:%d] %s\n",
      exploded.year, exploded.month, exploded.day_of_month, exploded.hour,
      exploded.minute, exploded.second, exploded.millisecond,
      LogLevelChar(record.level), static_cast<int>(record.pid),
      static_cast<int64_t>(record.tid), file_name.c_str(), record.line,
      record.message.c_str());
}

}  // namespace velo::vlog
