// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_LOG_LEVEL_H_
#define VELO_OBSERVABILITY_LOGGING_LOG_LEVEL_H_

namespace velo::vlog {

enum class LogLevel {
  kVerbose = 0,
  kDebug = 1,
  kInfo = 2,
  kWarning = 3,
  kError = 4,
  kFatal = 5,
};

constexpr char LogLevelChar(LogLevel level) {
  switch (level) {
    case LogLevel::kVerbose:
      return 'V';
    case LogLevel::kDebug:
      return 'D';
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

#endif  // VELO_OBSERVABILITY_LOGGING_LOG_LEVEL_H_
