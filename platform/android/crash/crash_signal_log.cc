#pragma allow_unsafe_buffers

// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/crash/crash_signal_log.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <unwind.h>

#include <atomic>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "base/process/process_handle.h"
#include "base/threading/platform_thread.h"

namespace velo {

namespace {

#if defined(__aarch64__)
constexpr const char* kArch = "arm64";
constexpr int kLrRegister = 30;
#elif defined(__arm__)
constexpr const char* kArch = "arm";
constexpr int kLrRegister = 14;
#else
constexpr const char* kArch = "unknown";
constexpr int kLrRegister = -1;
#endif

std::atomic<int> g_crash_log_fd{-1};
volatile sig_atomic_t g_handling_crash = 0;

constexpr size_t kBufferSize = 8 * 1024;

void WriteAll(int fd, const char* data, size_t size) {
  while (size > 0) {
    ssize_t written = write(fd, data, size);
    if (written <= 0) {
      return;
    }
    data += written;
    size -= static_cast<size_t>(written);
  }
}

size_t Appendf(char* buffer,
               size_t capacity,
               size_t used,
               const char* format,
               ...) {
  if (used >= capacity) {
    return used;
  }
  va_list args;
  va_start(args, format);
  int written = vsnprintf(buffer + used, capacity - used, format, args);
  va_end(args);
  if (written <= 0) {
    return used;
  }
  if (static_cast<size_t>(written) >= capacity - used) {
    return capacity;
  }
  return used + static_cast<size_t>(written);
}

// Convert a count of days since the Unix epoch to a civil date. This avoids
// localtime_r, which may take locks and is not safe in a signal handler.
void CivilFromDays(int64_t days, int* year, int* month, int* day) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(days - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t y = static_cast<int64_t>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1;
  const unsigned m = mp < 10 ? mp + 3 : mp - 9;
  *year = static_cast<int>(y + (m <= 2));
  *month = static_cast<int>(m);
  *day = static_cast<int>(d);
}

void FormatUtcMillis(int64_t millis, char* out, size_t size) {
  const int64_t seconds = millis / 1000;
  const int64_t days = seconds / 86400;
  int64_t day_seconds = seconds % 86400;
  if (day_seconds < 0) {
    day_seconds += 86400;
  }
  int year;
  int month;
  int day;
  CivilFromDays(days, &year, &month, &day);
  const int hour = static_cast<int>(day_seconds / 3600);
  const int minute = static_cast<int>((day_seconds % 3600) / 60);
  const int second = static_cast<int>(day_seconds % 60);
  const int ms = static_cast<int>(millis % 1000);
  snprintf(out, size, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", year, month, day,
           hour, minute, second, ms);
}

struct UnwindState {
  uintptr_t buffer_address;
  size_t capacity;
  size_t used;
  int frame_count;
  bool skipped_self;
};

_Unwind_Reason_Code TraceFrame(_Unwind_Context* context, void* arg) {
  UnwindState* state = static_cast<UnwindState*>(arg);
  uintptr_t ip = _Unwind_GetIP(context);
  if (ip == 0) {
    return _URC_NO_REASON;
  }
  if (!state->skipped_self) {
    state->skipped_self = true;
    return _URC_NO_REASON;
  }
  char* buffer = reinterpret_cast<char*>(state->buffer_address);
  state->used =
      Appendf(buffer, state->capacity, state->used, "#%02d pc=0x%lx\n",
              state->frame_count + 1, static_cast<unsigned long>(ip));
  ++state->frame_count;
  if (state->frame_count >= 24 || state->used >= state->capacity) {
    return _URC_END_OF_STACK;
  }
  return _URC_NO_REASON;
}

}  // namespace

void InitializeCrashSignalLog() {
  if (g_crash_log_fd.load(std::memory_order_relaxed) >= 0) {
    return;
  }
  base::FilePath app_data;
  if (!base::PathService::Get(base::DIR_ANDROID_APP_DATA, &app_data)) {
    return;
  }
  base::FilePath log_dir = app_data.AppendASCII("velo")
                               .AppendASCII("diagnostics")
                               .AppendASCII("logs");
  base::CreateDirectory(log_dir);
  base::FilePath path = log_dir.AppendASCII(
      "browser-" + std::to_string(base::GetCurrentProcId()) + ".log");
  int fd = open(path.value().c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                0600);
  if (fd >= 0) {
    g_crash_log_fd.store(fd, std::memory_order_release);
  }
}

void WriteCrashLogLine(const char* data, unsigned long size) {
  int fd = g_crash_log_fd.load(std::memory_order_acquire);
  if (fd >= 0 && data && size > 0) {
    WriteAll(fd, data, static_cast<size_t>(size));
  }
}

bool VeloCrashSignalHandler(int signal, siginfo_t* info, ucontext_t* context) {
  if (g_handling_crash) {
    return false;
  }
  g_handling_crash = 1;

  struct timespec now;
  clock_gettime(CLOCK_REALTIME, &now);
  const int64_t now_ms =
      static_cast<int64_t>(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
  char time_text[40];
  FormatUtcMillis(now_ms, time_text, sizeof(time_text));

  char buffer[kBufferSize];
  size_t used = 0;
  const int tid =
      base::PlatformThread::CurrentId().truncate_to_int32_for_display_only();
  const uintptr_t fault = info ? reinterpret_cast<uintptr_t>(info->si_addr) : 0;
  const int code = info ? info->si_code : 0;

  uintptr_t pc = 0;
  uintptr_t lr = 0;
  uintptr_t sp = 0;
#if defined(__aarch64__) || defined(__arm__)
  if (context) {
    pc = static_cast<uintptr_t>(context->uc_mcontext.pc);
    sp = static_cast<uintptr_t>(context->uc_mcontext.sp);
    lr = static_cast<uintptr_t>(context->uc_mcontext.regs[kLrRegister]);
  }
#endif

  // Record the exact time and crash registers first. The register dump is
  // always available even if the best-effort unwinder below fails. Crashpad's
  // minidump (uploaded on next start) contains the authoritative full stack.
  used =
      Appendf(buffer, sizeof(buffer), used,
              "[%s][F][%d,%d][crash] onCrashHappen kind=native time_ms=%lld "
              "time_utc=%s arch=%s signal=%d code=%d fault=0x%lx "
              "stack_source=native_minidump\n"
              "stack: #00 pc=0x%lx lr=0x%lx sp=0x%lx\n",
              time_text, static_cast<int>(base::GetCurrentProcId()), tid,
              static_cast<long long>(now_ms), time_text, kArch, signal, code,
              static_cast<unsigned long>(fault), static_cast<unsigned long>(pc),
              static_cast<unsigned long>(lr), static_cast<unsigned long>(sp));
  UnwindState state{reinterpret_cast<uintptr_t>(buffer), sizeof(buffer), used,
                    0, false};
  _Unwind_Backtrace(&TraceFrame, &state);
  used = state.used;

  int fd = g_crash_log_fd.load(std::memory_order_acquire);
  if (fd >= 0) {
    WriteAll(fd, buffer, used);
  }
  g_handling_crash = 0;
  return false;
}

}  // namespace velo
