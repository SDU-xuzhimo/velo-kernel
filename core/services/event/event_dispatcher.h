// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_EVENT_EVENT_DISPATCHER_H_
#define VELO_CORE_SERVICES_EVENT_EVENT_DISPATCHER_H_

#include <string>

#include "base/memory/raw_ptr.h"

namespace velo {

// Receives events emitted by the Velo runtime. Implemented by the platform
// layer (e.g. the Android JNI bridge) so that velo::core stays free of any
// platform/JNI types.
class EventSink {
 public:
  virtual ~EventSink() = default;

  virtual void OnEvent(const std::string& type, const std::string& payload) = 0;
};

// Single fan-out point for runtime events. velo::core owns one; the platform
// layer installs exactly one EventSink.
class EventDispatcher {
 public:
  EventDispatcher();
  EventDispatcher(const EventDispatcher&) = delete;
  EventDispatcher& operator=(const EventDispatcher&) = delete;
  ~EventDispatcher();

  void SetSink(EventSink* sink) { sink_ = sink; }

  // Dispatches |type|/|payload| to the installed sink, if any.
  void Dispatch(const std::string& type, const std::string& payload);

 private:
  raw_ptr<EventSink> sink_ = nullptr;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_EVENT_EVENT_DISPATCHER_H_
