// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/signaling/signaling_client.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/rand_util.h"
#include "base/time/time.h"
#include "base/values.h"

namespace velo {

namespace {

constexpr base::TimeDelta kHeartbeatInterval = base::Seconds(20);
constexpr base::TimeDelta kPongTimeout = base::Seconds(10);
constexpr base::TimeDelta kHeartbeatRetryDelay = base::Seconds(5);
constexpr int kMaxHeartbeatMisses = 2;
constexpr int kMaxReconnectDelaySeconds = 30;

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

}  // namespace

SignalingClient::SignalingClient(WebSocketTransport* transport,
                                 SessionProvider* session,
                                 EventDispatcher* dispatcher,
                                 std::string url)
    : transport_(transport),
      session_(session),
      dispatcher_(dispatcher),
      url_(std::move(url)) {}

SignalingClient::~SignalingClient() {
  observers_.Clear();
  handler_ = nullptr;
  manual_disconnect_ = true;
  Disconnect();
}

void SignalingClient::AddObserver(Observer* observer) {
  if (observer) {
    observers_.AddObserver(observer);
  }
}

void SignalingClient::RemoveObserver(Observer* observer) {
  if (observer) {
    observers_.RemoveObserver(observer);
  }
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
  reconnect_timer_.Stop();
  if (!network_available_) {
    return;
  }
  if (!session_ || !session_->IsLoggedIn() || session_->session_token().empty()) {
    return;
  }
  if (state_ != State::kDisconnected) {
    return;
  }
  manual_disconnect_ = false;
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
  manual_disconnect_ = true;
  offline_since_.reset();
  auth_timeout_timer_.Stop();
  reconnect_timer_.Stop();
  StopHeartbeat();
  if (state_ == State::kDisconnected) {
    return;
  }
  transport_->Close();
  SetState(State::kDisconnected);
}

void SignalingClient::SetNetworkAvailable(bool available) {
  if (network_available_ == available) {
    return;
  }
  LOG(INFO) << "[velo.signaling] network available=" << available;
  network_available_ = available;
  if (!available) {
    reconnect_timer_.Stop();
    auth_timeout_timer_.Stop();
    StopHeartbeat();
    if (state_ != State::kDisconnected) {
      MarkOfflineStart();
      transport_->Close();
      SetState(State::kDisconnected, 0, "network offline");
    }
    return;
  }

  if (state_ == State::kDisconnected && session_ && session_->IsLoggedIn() &&
      !session_->session_token().empty()) {
    reconnect_timer_.Stop();
    Connect();
  }
}

void SignalingClient::OnAppForeground() {
  if (!network_available_ || !session_ || !session_->IsLoggedIn() ||
      session_->session_token().empty()) {
    return;
  }
  if (state_ == State::kDisconnected) {
    LOG(INFO) << "[velo.signaling] foreground reconnect";
    reconnect_timer_.Stop();
    Connect();
  }
}

void SignalingClient::OnOpen() {
  if (state_ != State::kConnecting) {
    return;
  }
  SetState(State::kAuthenticating);
  if (!SendAuthFrame()) {
    transport_->Close();
    SetState(State::kDisconnected);
    ScheduleReconnect(0, "auth frame failed");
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

  // 任意合法入站消息都说明连接仍然存活。
  if (awaiting_pong_) {
    awaiting_pong_ = false;
    heartbeat_misses_ = 0;
    pong_timeout_timer_.Stop();
  }
  if (*type == "pong") {
    return;
  }

  if (*type == "auth.ok") {
    // 登出/超时后迟到的 auth.ok 不能把状态改回 ready。
    if (state_ != State::kAuthenticating) {
      return;
    }
    auth_timeout_timer_.Stop();
    const bool reconnected = had_ready_;
    int64_t downtime_ms = 0;
    if (offline_since_) {
      downtime_ms = (base::TimeTicks::Now() - *offline_since_).InMilliseconds();
      offline_since_.reset();
    }
    had_ready_ = true;
    reconnect_attempt_ = 0;
    SetState(State::kReady);
    StartHeartbeat();
    if (reconnected) {
      base::Value::Dict payload;
      payload.Set("downtime_ms", static_cast<double>(downtime_ms));
      dispatcher_->Dispatch("signaling.reconnected", WriteJson(payload));
    }
    return;
  }
  if (*type == "auth.error") {
    if (state_ != State::kAuthenticating) {
      return;
    }
    auth_timeout_timer_.Stop();
    // 服务端拒绝认证：走统一登出，不再重连。
    manual_disconnect_ = true;
    StopHeartbeat();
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
  StopHeartbeat();
  if (!manual_disconnect_ && had_ready_) {
    MarkOfflineStart();
  }
  const bool was_active = state_ != State::kDisconnected;
  SetState(State::kDisconnected, code, reason);
  if (code == 4001 && was_active && session_) {
    manual_disconnect_ = true;
    session_->OnUnauthorized();
    return;
  }
  if (!manual_disconnect_) {
    ScheduleReconnect(code, reason);
  }
}

void SignalingClient::OnError(int net_error) {
  auth_timeout_timer_.Stop();
  StopHeartbeat();
  if (!manual_disconnect_ && had_ready_) {
    MarkOfflineStart();
  }
  SetState(State::kDisconnected);
  if (!manual_disconnect_) {
    ScheduleReconnect(net_error, "network error");
  }
}

void SignalingClient::OnAuthTimeout() {
  if (state_ != State::kConnecting &&
      state_ != State::kAuthenticating) {
    return;
  }
  // 认证超时是连接问题，不清除登录凭证。
  if (had_ready_) {
    MarkOfflineStart();
  }
  transport_->Close();
  SetState(State::kDisconnected);
  if (!manual_disconnect_) {
    ScheduleReconnect(0, "auth timeout");
  }
}

void SignalingClient::ScheduleReconnect(int code, const std::string& reason) {
  if (manual_disconnect_ || !network_available_ || !session_ ||
      !session_->IsLoggedIn() || session_->session_token().empty()) {
    return;
  }
  if (reconnect_timer_.IsRunning()) {
    return;
  }
  const int delay_ms = NextReconnectDelayMs();
  ++reconnect_attempt_;
  base::Value::Dict payload;
  payload.Set("attempt", reconnect_attempt_);
  payload.Set("retry_in_ms", delay_ms);
  payload.Set("reason", reason);
  if (code != 0) {
    payload.Set("code", code);
  }
  dispatcher_->Dispatch("signaling.reconnect", WriteJson(payload));
  reconnect_timer_.Start(FROM_HERE, base::Milliseconds(delay_ms), this,
                         &SignalingClient::Connect);
}

int SignalingClient::NextReconnectDelayMs() const {
  const int exponent = std::min(reconnect_attempt_, 5);
  int base_ms = 1000 * (1 << exponent);
  base_ms = std::min(base_ms, kMaxReconnectDelaySeconds * 1000);
  const int jitter_ms = base_ms / 5;
  return base_ms + base::RandInt(-jitter_ms, jitter_ms);
}

void SignalingClient::MarkOfflineStart() {
  if (had_ready_ && !offline_since_) {
    offline_since_ = base::TimeTicks::Now();
  }
}

void SignalingClient::StartHeartbeat() {
  StopHeartbeat();
  heartbeat_timer_.Start(FROM_HERE, kHeartbeatInterval, this,
                         &SignalingClient::SendHeartbeat);
}

void SignalingClient::StopHeartbeat() {
  heartbeat_timer_.Stop();
  pong_timeout_timer_.Stop();
  awaiting_pong_ = false;
  heartbeat_misses_ = 0;
}

void SignalingClient::SendHeartbeat() {
  if (state_ != State::kReady) {
    return;
  }
  if (awaiting_pong_) {
    ++heartbeat_misses_;
    if (heartbeat_misses_ >= kMaxHeartbeatMisses) {
      transport_->Close();
      SetState(State::kDisconnected, 4000, "heartbeat timeout");
      if (!manual_disconnect_) {
        ScheduleReconnect(4000, "heartbeat timeout");
      }
      return;
    }
  }
  awaiting_pong_ = true;
  SendMessage("ping", base::Value::Dict());
  pong_timeout_timer_.Start(FROM_HERE, kPongTimeout, this,
                            &SignalingClient::OnPongTimeout);
  heartbeat_timer_.Start(FROM_HERE, kHeartbeatInterval, this,
                         &SignalingClient::SendHeartbeat);
}

void SignalingClient::OnPongTimeout() {
  if (state_ != State::kReady || !awaiting_pong_) {
    return;
  }
  ++heartbeat_misses_;
  awaiting_pong_ = false;
  if (heartbeat_misses_ >= kMaxHeartbeatMisses) {
    transport_->Close();
    SetState(State::kDisconnected, 4000, "heartbeat timeout");
    if (!manual_disconnect_) {
      ScheduleReconnect(4000, "heartbeat timeout");
    }
    return;
  }
  heartbeat_timer_.Start(FROM_HERE, kHeartbeatRetryDelay, this,
                         &SignalingClient::SendHeartbeat);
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
  payload.Set("reconnect_attempt", reconnect_attempt_);
  if (code != 0) {
    payload.Set("code", code);
  }
  if (!reason.empty()) {
    payload.Set("reason", reason);
  }
  dispatcher_->Dispatch("signaling.state", WriteJson(payload));
  for (Observer& observer : observers_) {
    observer.OnSignalingStateChanged(state_);
  }
}

}  // namespace velo
