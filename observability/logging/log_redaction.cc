// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/observability/logging/log_redaction.h"

namespace velo::logging {

std::string RedactSecret(const std::string& secret) {
  if (secret.empty()) {
    return std::string();
  }
  return "<redacted>";
}

}  // namespace velo::logging
