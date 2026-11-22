// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/signaling/signaling_client.h"

#include <optional>
#include <utility>

#include "base/json/json_reader.h"
#include "base/location.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "base/time/time.h"

namespace velo {

SignalingClient::SignalingClient(WebSocketTransport* transport,
                                 SessionProvider* session,
                                 EventDispatcher* dispatcher,
                                 std::string url)
    : transport_(transport),
      session_(session),
      dispatcher_(dispatcher),
      url_(std::move(url)) {}

SignalingClient::~SignalingClient() {
  observer_ = nullptr;
  handler_ = nullptr;
  auth_timeout_timer_.Stop();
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
  auth_timeout_timer_.Start(FROM_HERE, base::Seconds(10), this,
                            &SignalingClient::OnAuthTimeout);
  transport_->Connect(url_, this);
}

bool SignalingClient::SendMessage(const std::string& type,
                                  base::Value::Dict data) {
  if (state_ != State::kReady || !transport_) {
    return false;
  }
  base::Value::Dict message;
  message.Set("v", 1);
  message.Set("id", static_cast<double>(next_message_id_++));
  message.Set("type", type);
  message.Set("data", std::move(data));
  std::optional<std::string> json = base::WriteJson(message);
  if (!json) {
    return false;
  }
  transport_->SendText(*json);
  return true;
}

void SignalingClient::Disconnect() {
  auth_timeout_timer_.Stop();
  if (state_ == State::kDisconnected) {
    return;
  }
  transport_->Close();
  SetState(State::kDisconnected);
}

void SignalingClient::OnOpen() {
  if (state_ != State::kConnecting) {
    return;
  }
  SetState(State::kAuthenticating);
  if (!SendAuthFrame()) {
    transport_->Close();
    SetState(State::kDisconnected);
  }
}

void SignalingClient::OnTextMessage(const std::string& text) {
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
    // 登出/超时后迟到的 auth.ok 不能把状态改回 ready。
    if (state_ != State::kAuthenticating) {
      return;
    }
    auth_timeout_timer_.Stop();
    SetState(State::kReady);
    return;
  }
  if (*type == "auth.error") {
    if (state_ != State::kAuthenticating) {
      return;
    }
    auth_timeout_timer_.Stop();
    // 服务端拒绝认证：走统一登出。
    transport_->Close();
    SetState(State::kDisconnected);
    if (session_) {
      session_->OnUnauthorized();
    }
    return;
  }

  if (state_ != State::kReady || !handler_) {
    return;
  }
  const base::Value::Dict* data = message->FindDict("data");
  base::Value::Dict empty;
  handler_->OnSignalingMessage(*type, data ? *data : empty);
}

void SignalingClient::OnClose(int code, const std::string& reason) {
  auth_timeout_timer_.Stop();
  const bool was_active = state_ != State::kDisconnected;
  SetState(State::kDisconnected, code, reason);
  if (code == 4001 && was_active && session_) {
    session_->OnUnauthorized();
  }
}

void SignalingClient::OnError(int net_error) {
  auth_timeout_timer_.Stop();
  SetState(State::kDisconnected);
}

void SignalingClient::OnAuthTimeout() {
  if (state_ != State::kConnecting &&
      state_ != State::kAuthenticating) {
    return;
  }
  // 认证超时是连接问题，不清除登录凭证。
  transport_->Close();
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
  if (observer_) {
    observer_->OnSignalingStateChanged(state_);
  }
}

}  // namespace velo
