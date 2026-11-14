// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/base64.h"
#include "base/process/process_handle.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloLog_jni.h"

#include "velo/observability/logging/log_record.h"
#include "velo/observability/logging/velo_logger.h"

using base::android::ConvertJavaStringToUTF8;
using jni_zero::JavaRef;

namespace velo {

namespace {

vlog::LogLevel FromAndroidPriority(jint priority) {
  // android.util.Log: VERBOSE=2 DEBUG=3 INFO=4 WARN=5 ERROR=6 ASSERT=7
  switch (priority) {
    case 2:
      return vlog::LogLevel::kVerbose;
    case 3:
      return vlog::LogLevel::kDebug;
    case 4:
      return vlog::LogLevel::kInfo;
    case 5:
      return vlog::LogLevel::kWarning;
    case 6:
      return vlog::LogLevel::kError;
    case 7:
      return vlog::LogLevel::kFatal;
    default:
      return vlog::LogLevel::kInfo;
  }
}

}  // namespace

// 一次 JNI 提交一批记录，每行：
//   <priority>\t<tid>\t<timestamp_ms>\t<base64(module)>\t<base64(message)>
static void JNI_VeloLog_AppendBatch(JNIEnv* env,
                                    const JavaRef<jstring>& batch) {
  const std::string data = ConvertJavaStringToUTF8(env, batch);
  const base::ProcessId pid = base::GetCurrentProcId();

  for (const std::string& line : base::SplitString(
           data, "\n", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
    if (line.empty()) {
      continue;
    }
    const std::vector<std::string> fields = base::SplitString(
        line, "\t", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
    if (fields.size() != 5) {
      continue;
    }

    int priority = 0;
    int tid = 0;
    int64_t timestamp_ms = 0;
    std::string module;
    std::string message;
    if (!base::StringToInt(fields[0], &priority) ||
        !base::StringToInt(fields[1], &tid) ||
        !base::StringToInt64(fields[2], &timestamp_ms) ||
        !base::Base64Decode(fields[3], &module) ||
        !base::Base64Decode(fields[4], &message)) {
      continue;
    }

    vlog::LogRecord record;
    record.level = FromAndroidPriority(priority);
    record.timestamp_ms = timestamp_ms;
    record.pid = pid;
    record.tid = tid;
    record.module = std::move(module);
    record.message = std::move(message);
    vlog::VeloLogger::Get()->Log(record);
  }
}

}  // namespace velo

DEFINE_JNI(VeloLog)
