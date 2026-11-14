// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_OBSERVABILITY_LOGGING_CHROMIUM_LOG_BRIDGE_H_
#define VELO_OBSERVABILITY_LOGGING_CHROMIUM_LOG_BRIDGE_H_

namespace velo {

// 初始化 Velo 日志系统。必须在浏览器进程、且早于大量 LOG 输出时调用。
// - enable_file_logging：是否把日志落到本地文件（V1 只在浏览器进程开启）。
// 无论是否落盘，都会注册 base::logging 的 handler，把 native LOG 桥接进来。
void InitializeVLog(bool enable_file_logging);

}  // namespace velo

#endif  // VELO_OBSERVABILITY_LOGGING_CHROMIUM_LOG_BRIDGE_H_
