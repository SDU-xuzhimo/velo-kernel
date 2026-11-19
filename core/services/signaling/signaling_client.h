// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_SIGNALING_SIGNALING_CLIENT_H_
#define VELO_CORE_SERVICES_SIGNALING_SIGNALING_CLIENT_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "base/timer/timer.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/core/services/signaling/signaling_transport.h"

namespace velo {

// 最小信令客户端：连接 -> 首帧 auth.login -> auth.ok；4001 统一登出。
// A4 不做心跳/重连。
class SignalingClient : public SignalingTransportDelegate {
 public:
  enum class State {
    kDisconnected,
    kConnecting,
    kAuthenticating,
    kReady,
  };

  SignalingClient(SignalingTransport* transport,
                  SessionProvider* session,
                  EventDispatcher* dispatcher,
                  std::string url);
  SignalingClient(const SignalingClient&) = delete;
  SignalingClient& operator=(const SignalingClient&) = delete;
  ~SignalingClient() override;

  void Connect();
  void Disconnect();
  State state() const { return state_; }
  std::string GetStateString() const;

  // SignalingTransportDelegate:
  void OnTransportOpen() override;
  void OnTransportText(const std::string& text) override;
  void OnTransportClosed(int code, const std::string& reason) override;
  void OnTransportError() override;

 private:
  bool SendAuthFrame();
  void OnAuthTimeout();
  void SetState(State state, int code = 0, const std::string& reason = "");

  raw_ptr<SignalingTransport> transport_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  std::string url_;
  State state_ = State::kDisconnected;
  base::OneShotTimer auth_timeout_timer_;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_SIGNALING_SIGNALING_CLIENT_H_
