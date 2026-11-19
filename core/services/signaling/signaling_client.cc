// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/signaling/signaling_client.h"

#include <optional>
#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"

namespace velo {

SignalingClient::SignalingClient(SignalingTransport* transport,
                                 SessionProvider* session,
                                 EventDispatcher* dispatcher,
                                 std::string url)
    : transport_(transport),
      session_(session),
      dispatcher_(dispatcher),
      url_(std::move(url)) {}

SignalingClient::~SignalingClient() {
  Disconnect();
}

std::string SignalingClient::GetStateString() const {
  switch (state_) {
    case State::kDisconnected:
      return "disconnected";
    case State::kConnecting:
      return "connecting";
    case State::kAuthenticating:
      return "authenticating";
    case State::kReady:
      return "ready";
  }
  return "disconnected";
}

void SignalingClient::Connect() {
  if (!session_ || !session_->IsLoggedIn() || session_->session_token().empty()) {
    return;
  }
  if (state_ != State::kDisconnected) {
    return;
  }
  SetState(State::kConnecting);
  transport_->Connect(url_, this);
}

void SignalingClient::Disconnect() {
  if (state_ == State::kDisconnected) {
    return;
  }
  transport_->Close();
  SetState(State::kDisconnected);
}

void SignalingClient::OnTransportOpen() {
  if (state_ != State::kConnecting) {
    return;
  }
  SetState(State::kAuthenticating);
  if (!SendAuthFrame()) {
    transport_->Close();
    SetState(State::kDisconnected);
  }
}

void SignalingClient::OnTransportText(const std::string& text) {
  std::optional<base::Value::Dict> message =
      base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  if (!message) {
    return;
  }
  const std::string* type = message->FindString("type");
  if (!type) {
    return;
  }

  if (*type == "auth.ok") {
    SetState(State::kReady);
    return;
  }
  if (*type == "auth.error") {
    // 服务端拒绝认证：走统一登出。
    transport_->Close();
    SetState(State::kDisconnected);
    if (session_) {
      session_->OnUnauthorized();
    }
  }
}

void SignalingClient::OnTransportClosed(int code, const std::string& reason) {
  SetState(State::kDisconnected, code, reason);
  if (code == 4001 && session_) {
    session_->OnUnauthorized();
  }
}

void SignalingClient::OnTransportError() {
  SetState(State::kDisconnected);
}

bool SignalingClient::SendAuthFrame() {
  if (!transport_ || !session_) {
    return false;
  }
  base::Value::Dict data;
  data.Set("session_token", session_->session_token());
  data.Set("device_id", session_->device().id);

  base::Value::Dict message;
  message.Set("v", 1);
  message.Set("id", "auth-1");
  message.Set("type", "auth.login");
  message.Set("data", std::move(data));

  std::optional<std::string> json = base::WriteJson(message);
  if (!json) {
    return false;
  }
  transport_->SendText(*json);
  return true;
}

void SignalingClient::SetState(State state,
                               int code,
                               const std::string& reason) {
  state_ = state;
  base::Value::Dict payload;
  payload.Set("state", GetStateString());
  if (code != 0) {
    payload.Set("code", code);
  }
  if (!reason.empty()) {
    payload.Set("reason", reason);
  }
  std::optional<std::string> json = base::WriteJson(payload);
  dispatcher_->Dispatch("signaling.state", json ? *json : std::string("{}"));
}

}  // namespace velo
