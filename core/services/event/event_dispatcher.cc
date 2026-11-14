// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/event/event_dispatcher.h"

namespace velo {

EventDispatcher::EventDispatcher() = default;
EventDispatcher::~EventDispatcher() = default;

void EventDispatcher::Dispatch(const std::string& type,
                               const std::string& payload) {
  if (sink_) {
    sink_->OnEvent(type, payload);
  }
}

}  // namespace velo
