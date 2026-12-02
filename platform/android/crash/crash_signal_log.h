// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_CRASH_CRASH_SIGNAL_LOG_H_
#define VELO_PLATFORM_ANDROID_CRASH_CRASH_SIGNAL_LOG_H_

#include <signal.h>
#include <ucontext.h>

namespace velo {

// Opens an append-only descriptor for the browser log so the crash signal
// handler can write without allocating or taking locks.
void InitializeCrashSignalLog();

// Crashpad first-chance handler. It writes a single onCrashHappen record and
// returns false so Crashpad still produces a minidump.
bool VeloCrashSignalHandler(int signal, siginfo_t* info, ucontext_t* context);

// Writes an already-formatted line to the crash log descriptor. Used by the
// Java crash bridge as well. Safe to call from any thread.
void WriteCrashLogLine(const char* data, unsigned long size);

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_CRASH_CRASH_SIGNAL_LOG_H_
