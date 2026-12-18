// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_SIGNALING_SIGNALING_CLIENT_H_
#define VELO_CORE_SERVICES_SIGNALING_SIGNALING_CLIENT_H_

#include <cstdint>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "base/values.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/core/services/net/websocket_transport.h"

namespace velo {

// 信令客户端：连接 -> 首帧 auth.login -> auth.ok；之后路由业务消息。
// 内置应用层心跳与指数退避重连；会话失效不重连。
class SignalingClient : public WebSocketTransportDelegate {
 public:
  enum class State {
    kDisconnected,
    kConnecting,
    kAuthenticating,
    kReady,
  };

  // 业务消息处理器。认证类消息由 SignalingClient 自己消费，不转发。
  class Handler {
   public:
    virtual ~Handler() = default;
    virtual void OnSignalingMessage(const std::string& type,
                                    const base::Value::Dict& data) = 0;
  };

  class Observer {
   public:
    virtual ~Observer() = default;
    virtual void OnSignalingStateChanged(State state) = 0;
  };

  SignalingClient(WebSocketTransport* transport,
                  SessionProvider* session,
                  EventDispatcher* dispatcher,
                  std::string url);
  SignalingClient(const SignalingClient&) = delete;
  SignalingClient& operator=(const SignalingClient&) = delete;
  ~SignalingClient() override;

  void Connect();
  void Disconnect();
  // 平台网络状态变化；离线时暂停重连，恢复在线时立即重连。
  void SetNetworkAvailable(bool available);
  // App 回到前台时调用；若当前断线则跳过退避立即重连。
  void OnAppForeground();
  State state() const { return state_; }
  std::string GetStateString() const;

  void SetHandler(Handler* handler) { handler_ = handler; }
  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);
  void ClearObservers() { observers_.Clear(); }
  // 仅在 ready 时发送业务 JSON；返回 false 表示未发送。
  bool SendMessage(const std::string& type, base::Value::Dict data);

  // WebSocketTransportDelegate:
  void OnOpen() override;
  void OnTextMessage(const std::string& text) override;
  void OnClose(int code, const std::string& reason) override;
  void OnError(int net_error) override;

 private:
  bool SendAuthFrame();
  void OnAuthTimeout();
  void ScheduleReconnect(int code, const std::string& reason);
  int NextReconnectDelayMs() const;
  void StartHeartbeat();
  void StopHeartbeat();
  void SendHeartbeat();
  void OnPongTimeout();
  void MarkOfflineStart();
  void SetState(State state, int code = 0, const std::string& reason = "");

  raw_ptr<WebSocketTransport> transport_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  raw_ptr<Handler> handler_ = nullptr;
  base::ObserverList<Observer>::Unchecked observers_;
  std::string url_;
  State state_ = State::kDisconnected;
  uint64_t next_message_id_ = 1;
  int reconnect_attempt_ = 0;
  int heartbeat_misses_ = 0;
  bool awaiting_pong_ = false;
  bool manual_disconnect_ = false;
  bool had_ready_ = false;
  bool network_available_ = true;
  std::optional<base::TimeTicks> offline_since_;
  base::OneShotTimer auth_timeout_timer_;
  base::OneShotTimer reconnect_timer_;
  base::OneShotTimer heartbeat_timer_;
  base::OneShotTimer pong_timeout_timer_;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_SIGNALING_SIGNALING_CLIENT_H_
