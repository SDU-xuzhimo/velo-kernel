// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/app/runtime/velo_runtime.h"

#include "base/functional/bind.h"
#include "base/logging.h"
#include "velo/app/session/session_manager.h"
#include "velo/core/services/auth/auth_client.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/core/services/net/websocket_transport.h"
#include "velo/core/services/signaling/signaling_message_router.h"
#include "velo/features/messaging/message_channel_manager.h"
#include "velo/features/messaging/message_store.h"
#include "velo/features/room/channel.h"
#include "velo/features/room/room_manager.h"

namespace velo {

VeloRuntime::VeloRuntime() = default;
VeloRuntime::~VeloRuntime() {
  if (signaling_client_) {
    signaling_client_->SetObserver(nullptr);
    signaling_client_->SetHandler(nullptr);
  }
}

std::string VeloRuntime::GetState() const {
  return running_ ? "running" : "stopped";
}

void VeloRuntime::InitializeAuth(
    std::unique_ptr<HttpTransport> http_transport,
    std::unique_ptr<TokenStore> token_store,
    std::string base_url) {
  if (session_manager_) {
    session_manager_->set_observer(nullptr);
  }
  if (signaling_client_) {
    signaling_client_->SetObserver(nullptr);
    signaling_client_->SetHandler(nullptr);
  }
  signaling_router_.reset();
  message_channels_.reset();
  room_manager_.reset();
  message_store_.reset();
  signaling_client_.reset();
  signaling_transport_.reset();
  session_manager_.reset();
  auth_client_.reset();
  token_store_.reset();
  http_transport_.reset();

  http_transport_ = std::move(http_transport);
  token_store_ = std::move(token_store);
  auth_client_ = std::make_unique<AuthClient>(http_transport_.get(),
                                              std::move(base_url));
  session_manager_ = std::make_unique<SessionManager>(
      auth_client_.get(), token_store_.get(), &event_dispatcher_);
}

void VeloRuntime::InitializeSignaling(
    std::unique_ptr<WebSocketTransport> transport,
    std::string url) {
  if (signaling_client_) {
    signaling_client_->SetObserver(nullptr);
    signaling_client_->SetHandler(nullptr);
  }
  signaling_router_.reset();
  message_channels_.reset();
  room_manager_.reset();
  signaling_client_.reset();
  signaling_transport_ = std::move(transport);
  if (!session_manager_) {
    return;
  }

  auth_cleanup_done_ = false;
  signaling_client_ = std::make_unique<SignalingClient>(
      signaling_transport_.get(), session_manager_.get(), &event_dispatcher_,
      std::move(url));
  room_manager_ = std::make_unique<RoomManager>(
      signaling_client_.get(), &event_dispatcher_);
  message_channels_ = std::make_unique<MessageChannelManager>(
      signaling_client_.get(), room_manager_.get(), session_manager_.get(),
      &event_dispatcher_, message_store_.get());

  signaling_router_ = std::make_unique<SignalingMessageRouter>();
  signaling_router_->RegisterHandler("room.joined", room_manager_.get());
  signaling_router_->RegisterHandler("room.left", room_manager_.get());
  signaling_router_->RegisterHandler("channels.list", room_manager_.get());
  signaling_router_->RegisterHandler("channel.created", room_manager_.get());
  signaling_router_->RegisterHandler("channel.updated", room_manager_.get());
  signaling_router_->RegisterHandler("channel.joined", room_manager_.get());
  signaling_router_->RegisterHandler("channel.left", room_manager_.get());
  signaling_router_->RegisterHandler("msg.ack", message_channels_.get());
  signaling_router_->RegisterHandler("msg.new", message_channels_.get());
  signaling_router_->RegisterHandler("msg.history", message_channels_.get());
  signaling_router_->RegisterHandler("msg.deleted", message_channels_.get());
  signaling_router_->RegisterHandler("error", message_channels_.get());

  signaling_client_->SetHandler(signaling_router_.get());
  signaling_client_->SetObserver(room_manager_.get());
  session_manager_->set_observer(this);
  room_manager_->Join("room-main");

}

void VeloRuntime::InitializeMessageStore(std::unique_ptr<MessageStore> store) {
  message_store_ = std::move(store);
  if (!message_store_) {
    return;
  }
  message_store_->Initialize(base::BindOnce([](bool ok) {
    if (!ok) {
      LOG(WARNING) << "[velo.store] message persistence unavailable";
    }
  }));
}

void VeloRuntime::OnAuthStateChanged(AuthState state) {
  if (!signaling_client_) {
    return;
  }
  switch (state) {
    case AuthState::kPasswordChangeRequired:
      if (room_manager_) {
        room_manager_->Leave();
      }
      signaling_client_->Disconnect();
      break;
    case AuthState::kLoggedIn:
      auth_cleanup_done_ = false;
      signaling_client_->Connect();
      break;
    case AuthState::kLoggedOut:
    case AuthState::kLoggingOut:
      // logging_out 之后还会收到 logged_out；只清理一次。
      if (auth_cleanup_done_) {
        break;
      }
      if (message_channels_) {
        message_channels_->ClearAll();
      }
      if (message_store_) {
        message_store_->ClearAll();
      }
      if (room_manager_) {
        room_manager_->Leave();
      }
      signaling_client_->Disconnect();
      auth_cleanup_done_ = true;
      break;
    default:
      break;
  }
}

void VeloRuntime::SetNetworkAvailable(bool available) {
  if (signaling_client_) {
    signaling_client_->SetNetworkAvailable(available);
  }
}

void VeloRuntime::OnAppForeground() {
  if (signaling_client_) {
    signaling_client_->OnAppForeground();
  }
}

void VeloRuntime::OpenChannel(const std::string& channel_id) {
  if (message_channels_) {
    message_channels_->OpenChannel(channel_id);
  }
}

void VeloRuntime::CloseChannel() {
  if (message_channels_) {
    message_channels_->CloseActiveChannel();
  }
}

void VeloRuntime::CreateChannel(const std::string& name,
                                const std::string& kind) {
  if (room_manager_) {
    room_manager_->CreateChannel(name, ChannelKindFromString(kind));
  }
}

void VeloRuntime::SendChatMessage(const std::string& body) {
  if (message_channels_) {
    message_channels_->SendText(body);
  }
}

void VeloRuntime::DeleteMessage(const std::string& message_id) {
  if (message_channels_) {
    message_channels_->DeleteMessage(message_id);
  }
}

std::string VeloRuntime::GetAuthState() const {
  return session_manager_ ? session_manager_->GetStateString()
                          : "uninitialized";
}

void VeloRuntime::Start() {
  if (running_) {
    return;
  }
  running_ = true;
  LOG(INFO) << "[velo] runtime started";
  RestoreCachedChannels();
  event_dispatcher_.Dispatch("started", "");
}

void VeloRuntime::RestoreCachedChannels() {
  if (!message_store_ || !room_manager_) {
    return;
  }
  message_store_->LoadChannels(
      "room-main",
      base::BindOnce(&VeloRuntime::OnCachedChannelsLoaded,
                     weak_factory_.GetWeakPtr()));
}

void VeloRuntime::OnCachedChannelsLoaded(std::vector<Channel> channels) {
  if (!running_ || !room_manager_ || channels.empty()) {
    return;
  }
  room_manager_->RestoreChannels(std::move(channels));
}

void VeloRuntime::Stop() {
  if (!running_) {
    return;
  }
  running_ = false;
  LOG(INFO) << "[velo] runtime stopped";
  event_dispatcher_.Dispatch("stopped", "");
}

std::string VeloRuntime::Ping(const std::string& message) {
  LOG(INFO) << "[velo] ping: " << message;
  event_dispatcher_.Dispatch("ping", message);
  return "pong:" + message;
}

}  // namespace velo
