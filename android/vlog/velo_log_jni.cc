// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/process/process_handle.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloLog_jni.h"

#include "velo/core/vlog/log_record.h"
#include "velo/core/vlog/velo_logger.h"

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

// Java VeloLog -> 进程内 VeloLogger -> 同一个 browser-<pid>.log。
static void JNI_VeloLog_Append(JNIEnv* env,
                               jint priority,
                               const JavaRef<jstring>& module,
                               const JavaRef<jstring>& message,
                               jlong timestamp_ms,
                               jint tid) {
  vlog::LogRecord record;
  record.level = FromAndroidPriority(priority);
  record.timestamp_ms = timestamp_ms;
  record.pid = base::GetCurrentProcId();
  record.tid = tid;
  record.module = ConvertJavaStringToUTF8(env, module);
  record.message = ConvertJavaStringToUTF8(env, message);
  vlog::VeloLogger::Get()->Log(record);
}

}  // namespace velo

DEFINE_JNI(VeloLog)
