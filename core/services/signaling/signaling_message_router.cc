// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/signaling/signaling_message_router.h"

namespace velo {

SignalingMessageRouter::SignalingMessageRouter() = default;
SignalingMessageRouter::~SignalingMessageRouter() = default;

void SignalingMessageRouter::RegisterHandler(
    const std::string& type,
    SignalingClient::Handler* handler) {
  handlers_[type] = handler;
}

void SignalingMessageRouter::UnregisterHandler(
    SignalingClient::Handler* handler) {
  for (auto it = handlers_.begin(); it != handlers_.end();) {
    if (it->second == handler) {
      it = handlers_.erase(it);
    } else {
      ++it;
    }
  }
}

void SignalingMessageRouter::OnSignalingMessage(
    const std::string& type,
    const base::Value::Dict& data) {
  auto it = handlers_.find(type);
  if (it != handlers_.end() && it->second) {
    it->second->OnSignalingMessage(type, data);
  }
}

}  // namespace velo
