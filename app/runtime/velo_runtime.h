// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_APP_RUNTIME_VELO_RUNTIME_H_
#define VELO_APP_RUNTIME_VELO_RUNTIME_H_

#include <string>

#include "velo/core/services/event/event_dispatcher.h"

namespace velo {

// Platform-independent heart of Velo. It owns all business state and knows
// nothing about Android or JNI; the platform layer drives it and observes it
// through EventDispatcher.
class VeloRuntime {
 public:
  VeloRuntime();
  VeloRuntime(const VeloRuntime&) = delete;
  VeloRuntime& operator=(const VeloRuntime&) = delete;
  ~VeloRuntime();

  void Start();
  void Stop();
  bool IsRunning() const { return running_; }

  // 供平台层在 Activity 重建后查询状态（后续扩展为登录态）。
  std::string GetState() const;

  // Minimal Java<->C++ round trip used by the bubble skeleton.
  std::string Ping(const std::string& message);

  EventDispatcher& event_dispatcher() { return event_dispatcher_; }

 private:
  bool running_ = false;
  EventDispatcher event_dispatcher_;
};

}  // namespace velo

#endif  // VELO_APP_RUNTIME_VELO_RUNTIME_H_
