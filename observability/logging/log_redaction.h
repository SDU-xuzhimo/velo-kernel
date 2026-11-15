// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_LOG_REDACTION_H_
#define VELO_OBSERVABILITY_LOGGING_LOG_REDACTION_H_

#include <string>

namespace velo::logging {

// 非空敏感值（token、密码、Authorization）统一替换为 <redacted>。
// 空字符串保持为空，便于区分“没有值”。
std::string RedactSecret(const std::string& secret);

}  // namespace velo::logging

#endif  // VELO_OBSERVABILITY_LOGGING_LOG_REDACTION_H_
