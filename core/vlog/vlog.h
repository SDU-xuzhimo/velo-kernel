// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_VLOG_VLOG_H_
#define VELO_CORE_VLOG_VLOG_H_

// Velo 统一日志门面。C++ 侧直接复用 Chromium base::logging：
//   VELO_LOG(INFO) << "...";
//   VELO_LOG(WARNING) << "...";
//   VELO_LOG(ERROR) << "...";
// 这些日志会经过 chromum_log_bridge 安装的 handler，同时落到 logcat 与文件。
#define VELO_LOG(severity) LOG(severity)

#include "base/logging.h"
#include "velo/core/vlog/log_level.h"
#include "velo/core/vlog/log_record.h"
#include "velo/core/vlog/log_sink.h"
#include "velo/core/vlog/velo_logger.h"
#include "velo/core/vlog/vlog_formatter.h"

#endif  // VELO_CORE_VLOG_VLOG_H_
