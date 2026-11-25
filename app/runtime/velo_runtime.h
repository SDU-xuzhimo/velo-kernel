// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_APP_RUNTIME_VELO_RUNTIME_H_
#define VELO_APP_RUNTIME_VELO_RUNTIME_H_

#include <memory>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "velo/app/session/session_manager.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/features/room/channel.h"

namespace velo {

class AuthClient;
class HttpTransport;
class MessageChannelManager;
class MessageStore;
class RoomManager;
class SignalingClient;
class SignalingMessageRouter;
class WebSocketTransport;
class TokenStore;

// Platform-independent heart of Velo. It owns all business state and knows
// nothing about Android or JNI; the platform layer drives it and observes it
// through EventDispatcher.
class VeloRuntime : public SessionManager::Observer {
 public:
  VeloRuntime();
  VeloRuntime(const VeloRuntime&) = delete;
  VeloRuntime& operator=(const VeloRuntime&) = delete;
  ~VeloRuntime() override;

  void Start();
  void Stop();
  bool IsRunning() const { return running_; }

  // 供平台层在 Activity 重建后查询状态（运行状态）。
  std::string GetState() const;

  // 由平台层注入 HTTP/凭证存储实现，并创建认证栈。
  void InitializeAuth(std::unique_ptr<HttpTransport> http_transport,
                      std::unique_ptr<TokenStore> token_store,
                      std::string base_url);
  void InitializeSignaling(std::unique_ptr<WebSocketTransport> transport,
                           std::string url);
  void InitializeMessageStore(std::unique_ptr<MessageStore> store);
  SessionManager* session_manager() { return session_manager_.get(); }
  SignalingClient* signaling_client() { return signaling_client_.get(); }
  RoomManager* room_manager() { return room_manager_.get(); }
  MessageChannelManager* message_channels() { return message_channels_.get(); }
  std::string GetAuthState() const;

  // 平台网络/前台状态。
  void SetNetworkAvailable(bool available);
  void OnAppForeground();

  // 打开文字频道（服务端 join 后由 chat.channel.opened 通知 UI）。
  void OpenChannel(const std::string& channel_id);
  void CloseChannel();
  void CreateChannel(const std::string& name, const std::string& kind);

  // 调试/早期联调用：向当前文字频道发送文本。
  void SendChatMessage(const std::string& body);
  void DeleteMessage(const std::string& message_id);

  // SessionManager::Observer:
  void OnAuthStateChanged(AuthState state) override;

  // Minimal Java<->C++ round trip used by the bubble skeleton.
  std::string Ping(const std::string& message);

  EventDispatcher& event_dispatcher() { return event_dispatcher_; }

 private:
  void RestoreCachedChannels();
  void OnCachedChannelsLoaded(std::vector<Channel> channels);

  bool running_ = false;
  bool auth_cleanup_done_ = false;
  EventDispatcher event_dispatcher_;

  // 声明顺序保证析构顺序：session -> auth_client -> token_store -> transport。
  std::unique_ptr<HttpTransport> http_transport_;
  std::unique_ptr<TokenStore> token_store_;
  std::unique_ptr<AuthClient> auth_client_;
  std::unique_ptr<SessionManager> session_manager_;
  std::unique_ptr<MessageStore> message_store_;
  std::unique_ptr<WebSocketTransport> signaling_transport_;
  std::unique_ptr<SignalingClient> signaling_client_;
  std::unique_ptr<RoomManager> room_manager_;
  std::unique_ptr<MessageChannelManager> message_channels_;
  // 路由器最后声明，析构时先于 handler 销毁。
  std::unique_ptr<SignalingMessageRouter> signaling_router_;
  // 必须是最后一个成员。
  base::WeakPtrFactory<VeloRuntime> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_APP_RUNTIME_VELO_RUNTIME_H_
