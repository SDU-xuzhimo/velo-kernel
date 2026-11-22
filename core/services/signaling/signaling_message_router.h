// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_SIGNALING_SIGNALING_MESSAGE_ROUTER_H_
#define VELO_CORE_SERVICES_SIGNALING_SIGNALING_MESSAGE_ROUTER_H_

#include <map>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/values.h"
#include "velo/core/services/signaling/signaling_client.h"

namespace velo {

// 按消息 type 把 SignalingClient 的业务消息分发给对应领域。
class SignalingMessageRouter : public SignalingClient::Handler {
 public:
  SignalingMessageRouter();
  SignalingMessageRouter(const SignalingMessageRouter&) = delete;
  SignalingMessageRouter& operator=(const SignalingMessageRouter&) = delete;
  ~SignalingMessageRouter() override;

  void RegisterHandler(const std::string& type,
                       SignalingClient::Handler* handler);
  void UnregisterHandler(SignalingClient::Handler* handler);

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

 private:
  std::map<std::string, raw_ptr<SignalingClient::Handler>> handlers_;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_SIGNALING_SIGNALING_MESSAGE_ROUTER_H_
