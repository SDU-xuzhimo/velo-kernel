// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_VLOG_LOG_LEVEL_H_
#define VELO_CORE_VLOG_LOG_LEVEL_H_

namespace velo::vlog {

enum class LogLevel {
  kVerbose = 0,
  kInfo = 1,
  kWarning = 2,
  kError = 3,
  kFatal = 4,
};

constexpr char LogLevelChar(LogLevel level) {
  switch (level) {
    case LogLevel::kVerbose:
      return 'V';
    case LogLevel::kInfo:
      return 'I';
    case LogLevel::kWarning:
      return 'W';
    case LogLevel::kError:
      return 'E';
    case LogLevel::kFatal:
      return 'F';
  }
  return '?';
}

}  // namespace velo::vlog

#endif  // VELO_CORE_VLOG_LOG_LEVEL_H_
