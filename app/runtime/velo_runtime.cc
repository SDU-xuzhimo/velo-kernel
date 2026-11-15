// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/app/runtime/velo_runtime.h"

#include "base/logging.h"

namespace velo {

VeloRuntime::VeloRuntime() = default;
VeloRuntime::~VeloRuntime() = default;

std::string VeloRuntime::GetState() const {
  return running_ ? "running" : "stopped";
}

void VeloRuntime::Start() {
  if (running_) {
    return;
  }
  running_ = true;
  LOG(INFO) << "[velo] runtime started";
  event_dispatcher_.Dispatch("started", "");
}

void VeloRuntime::Stop() {
  if (!running_) {
    return;
  }
  running_ = false;
  LOG(INFO) << "[velo] runtime stopped";
  event_dispatcher_.Dispatch("stopped", "");
}

std::string VeloRuntime::Ping(const std::string& message) {
  LOG(INFO) << "[velo] ping: " << message;
  event_dispatcher_.Dispatch("ping", message);
  return "pong:" + message;
}

}  // namespace velo
