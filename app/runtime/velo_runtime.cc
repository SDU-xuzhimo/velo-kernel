// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/app/runtime/velo_runtime.h"

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "velo/app/session/session_manager.h"
#include "velo/core/services/auth/auth_client.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/core/services/net/websocket_transport.h"
#include "velo/core/services/signaling/signaling_message_router.h"
#include "velo/features/messaging/emoji.h"
#include "velo/features/messaging/message_channel_manager.h"
#include "velo/features/messaging/message_store.h"
#include "velo/features/download/download_manager.h"
#include "velo/features/download/download_store.h"
#include "velo/features/upload/upload_manager.h"
#include "velo/features/upload/upload_store.h"
#include "velo/features/room/channel.h"
#include "velo/core/services/net/download_transport.h"
#include "velo/core/services/net/upload_transport.h"
#include "velo/features/room/room_manager.h"
#if defined(VELO_ENABLE_VOICE)
#include "velo/features/voice/audio_device_factory.h"
#include "velo/features/voice/voice_room_manager.h"
#endif
#include "velo/features/support/support_client.h"
#include "base/files/file_path.h"
#include "base/task/sequenced_task_runner.h"

namespace velo {

struct VeloRuntime::VoiceState {
#if defined(VELO_ENABLE_VOICE)
  std::unique_ptr<AudioDeviceFactory> audio_device_factory;
  std::unique_ptr<VoiceRoomManager> voice_manager;
#endif
};

VeloRuntime::VeloRuntime()
    : voice_state_(std::make_unique<VoiceState>()) {}
VeloRuntime::~VeloRuntime() {
  if (signaling_client_) {
    signaling_client_->ClearObservers();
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
    signaling_client_->ClearObservers();
    signaling_client_->SetHandler(nullptr);
  }
  signaling_router_.reset();
#if defined(VELO_ENABLE_VOICE)
  voice_state_->voice_manager.reset();
#endif
  message_channels_.reset();
  room_manager_.reset();
  message_store_.reset();
  upload_manager_.reset();
  upload_transport_.reset();
  upload_store_.reset();
  download_manager_.reset();
  download_transport_.reset();
  download_store_.reset();
  signaling_client_.reset();
  signaling_transport_.reset();
  support_client_.reset();
  session_manager_.reset();
  auth_client_.reset();
  token_store_.reset();
  http_transport_.reset();

  http_transport_ = std::move(http_transport);
  token_store_ = std::move(token_store);
  const std::string support_base_url = base_url;
  auth_client_ = std::make_unique<AuthClient>(http_transport_.get(),
                                              std::move(base_url));
  session_manager_ = std::make_unique<SessionManager>(
      auth_client_.get(), token_store_.get(), &event_dispatcher_);
  support_client_ = std::make_unique<SupportClient>(
      http_transport_.get(), session_manager_.get(), &event_dispatcher_,
      support_base_url);
}

void VeloRuntime::InitializeSignaling(
    std::unique_ptr<WebSocketTransport> transport,
    std::string url) {
  if (signaling_client_) {
    signaling_client_->ClearObservers();
    signaling_client_->SetHandler(nullptr);
  }
  signaling_router_.reset();
#if defined(VELO_ENABLE_VOICE)
  voice_state_->voice_manager.reset();
#endif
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
#if defined(VELO_ENABLE_VOICE)
  voice_state_->voice_manager = std::make_unique<VoiceRoomManager>(
      signaling_client_.get(), &event_dispatcher_,
      base::SequencedTaskRunner::GetCurrentDefault(),
      voice_state_->audio_device_factory.get(), room_manager_.get());
#endif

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
  signaling_router_->RegisterHandler("channel.read", message_channels_.get());
  signaling_router_->RegisterHandler("error", message_channels_.get());
  signaling_router_->RegisterHandler("user.updated", message_channels_.get());
  signaling_router_->RegisterHandler("users.profiles", message_channels_.get());
  signaling_router_->RegisterHandler("stickers.list", message_channels_.get());
  signaling_router_->RegisterHandler("stickers.updated", message_channels_.get());
#if defined(VELO_ENABLE_VOICE)
  auto* voice_manager = voice_state_->voice_manager.get();
  signaling_router_->RegisterHandler("voice.joined", voice_manager);
  signaling_router_->RegisterHandler("voice.resumed", voice_manager);
  signaling_router_->RegisterHandler("voice.transport-created", voice_manager);
  signaling_router_->RegisterHandler("voice.transport-connected",
                                     voice_manager);
  signaling_router_->RegisterHandler("voice.produced", voice_manager);
  signaling_router_->RegisterHandler("voice.consumed", voice_manager);
  signaling_router_->RegisterHandler("voice.consumer-resumed", voice_manager);
  signaling_router_->RegisterHandler("voice.new-producer", voice_manager);
  signaling_router_->RegisterHandler("voice.state", voice_manager);
  signaling_router_->RegisterHandler("voice.peer-left", voice_manager);
  signaling_router_->RegisterHandler("voice.speaking-state", voice_manager);
  signaling_router_->RegisterHandler("voice.server-muted", voice_manager);
  signaling_router_->RegisterHandler("voice.left", voice_manager);
  signaling_router_->RegisterHandler("voice.error", voice_manager);
#endif

  signaling_client_->SetHandler(signaling_router_.get());
  signaling_client_->AddObserver(room_manager_.get());
  session_manager_->set_observer(this);
  room_manager_->Join("room-main");

}

void VeloRuntime::InitializeUpload(
    std::unique_ptr<UploadTransport> transport,
    std::unique_ptr<UploadStore> store,
    std::string base_url) {
  upload_manager_.reset();
  upload_transport_.reset();
  upload_store_ = std::move(store);
  upload_transport_ = std::move(transport);
  if (upload_store_) {
    upload_store_->Initialize(base::BindOnce([](bool) {}));
  }
  if (!session_manager_ || !http_transport_ || !upload_transport_) {
    return;
  }
  upload_manager_ = std::make_unique<UploadManager>(
      http_transport_.get(), upload_transport_.get(), session_manager_.get(),
      &event_dispatcher_, upload_store_.get(), std::move(base_url));
}

void VeloRuntime::InitializeDownload(
    std::unique_ptr<DownloadTransport> transport,
    std::unique_ptr<DownloadStore> store,
    std::string base_url,
    std::string cache_dir) {
  download_manager_.reset();
  download_transport_.reset();
  download_store_ = std::move(store);
  download_transport_ = std::move(transport);
  if (download_store_) {
    download_store_->Initialize(base::BindOnce([](bool) {}));
  }
  if (!session_manager_ || !download_transport_) {
    return;
  }
  DownloadOptions options;
  options.cache_dir = base::FilePath::FromUTF8Unsafe(cache_dir);
  download_manager_ = std::make_unique<DownloadManager>(
      http_transport_.get(), download_transport_.get(), session_manager_.get(),
      &event_dispatcher_, download_store_.get(), std::move(base_url),
      std::move(options));
}

#if defined(VELO_ENABLE_VOICE)
void VeloRuntime::InitializeVoice(std::unique_ptr<AudioDeviceFactory> factory) {
  voice_state_->voice_manager.reset();
  voice_state_->audio_device_factory = std::move(factory);
}
#endif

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
      if (download_manager_) {
        download_manager_->SetAccount("");
      }
      if (room_manager_) {
        room_manager_->Leave();
      }
      signaling_client_->Disconnect();
      break;
    case AuthState::kLoggedIn:
      auth_cleanup_done_ = false;
      if (upload_manager_) {
        upload_manager_->RestorePending();
      }
      if (download_manager_) {
        download_manager_->SetAccount(session_manager_->user().id);
        download_manager_->RestorePending();
      }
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
      if (download_manager_) {
        download_manager_->SetAccount("");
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

void VeloRuntime::CloseChannel(const std::string& channel_id) {
  if (message_channels_) {
    message_channels_->CloseChannel(channel_id);
  }
}

void VeloRuntime::LoadOlderMessages(const std::string& channel_id) {
  if (message_channels_) {
    message_channels_->LoadOlderMessages(channel_id);
  }
}

void VeloRuntime::CreateChannel(const std::string& name,
                                const std::string& kind) {
  if (room_manager_) {
    room_manager_->CreateChannel(name, ChannelKindFromString(kind));
  }
}

uint64_t VeloRuntime::StartUpload(const std::string& file_path,
                                  const std::string& display_name,
                                  const std::string& mime,
                                  const std::string& sha256,
                                  int64_t size_bytes) {
  if (!upload_manager_) {
    return 0;
  }
  UploadSource source;
  source.file_path = base::FilePath::FromUTF8Unsafe(file_path);
  source.display_name = display_name;
  source.mime = mime;
  source.sha256 = sha256;
  source.size_bytes = size_bytes;
  return upload_manager_->StartUpload(std::move(source));
}

uint64_t VeloRuntime::StartDownload(const std::string& file_id,
                                    const std::string& content_url,
                                    const std::string& display_name,
                                    const std::string& mime,
                                    const std::string& kind,
                                    const std::string& sha256,
                                    int64_t size_bytes,
                                    const std::string& destination_path,
                                    bool cache) {
  if (!download_manager_) {
    return 0;
  }
  DownloadRequest request;
  request.file_id = file_id;
  request.content_url = content_url;
  request.display_name = display_name;
  request.mime = mime;
  request.kind = kind;
  request.sha256 = sha256;
  request.size_bytes = size_bytes;
  request.destination_path = base::FilePath::FromUTF8Unsafe(destination_path);
  request.cache = cache;
  return download_manager_->StartDownload(std::move(request));
}

uint64_t VeloRuntime::StartCachedDownload(const std::string& file_id) {
  return StartCachedDownload(file_id, "original");
}

uint64_t VeloRuntime::StartCachedDownload(const std::string& file_id,
                                          const std::string& variant) {
  if (!download_manager_) {
    return 0;
  }
  return download_manager_->StartCachedDownload(file_id, variant);
}

void VeloRuntime::ClearDownloadCache() {
  if (download_manager_) {
    download_manager_->ClearCache();
  }
}

void VeloRuntime::RetryDownload(uint64_t download_id) {
  if (download_manager_) {
    download_manager_->RetryDownload(download_id);
  }
}

void VeloRuntime::CancelDownload(uint64_t download_id) {
  if (download_manager_) {
    download_manager_->CancelDownload(download_id);
  }
}

void VeloRuntime::RetryUpload(uint64_t upload_id) {
  if (upload_manager_) {
    upload_manager_->RetryUpload(upload_id);
  }
}

void VeloRuntime::CancelUpload(uint64_t upload_id) {
  if (upload_manager_) {
    upload_manager_->CancelUpload(upload_id);
  }
}

void VeloRuntime::SendChatMessage(const std::string& body) {
  if (message_channels_) {
    message_channels_->SendText(body);
  }
}

void VeloRuntime::SendChatAttachment(const std::string& file_id,
                                     const std::string& kind,
                                     const std::string& name,
                                     const std::string& mime,
                                     int64_t size_bytes,
                                     bool sticker) {
  if (!message_channels_ || file_id.empty()) {
    return;
  }
  Attachment attachment;
  attachment.file_id = file_id;
  attachment.kind = MessageKindFromString(kind);
  attachment.name = name;
  attachment.mime = mime;
  attachment.size_bytes = size_bytes;
  attachment.sticker = sticker;
  message_channels_->SendAttachment(attachment);
}

void VeloRuntime::DeleteMessage(const std::string& message_id) {
  if (message_channels_) {
    message_channels_->DeleteMessage(message_id);
  }
}

void VeloRuntime::UpdateProfile(const std::string& display_name,
                                const std::string& avatar_file_id) {
  if (session_manager_) {
    session_manager_->UpdateProfile(display_name, avatar_file_id);
  }
}

void VeloRuntime::SubmitSupportLog(const std::string& file_id,
                                   const std::string& app_version,
                                   const std::string& platform,
                                   const std::string& note) {
  if (support_client_) {
    support_client_->SubmitLog(file_id, app_version, platform, note);
  }
}

void VeloRuntime::SubmitSupportCrash(const std::string& file_id,
                                     const std::string& kind,
                                     const std::string& app_version,
                                     const std::string& platform,
                                     const std::string& device,
                                     const std::string& process_type,
                                     int64_t crash_time_ms,
                                     const std::string& signature) {
  if (support_client_) {
    support_client_->SubmitCrash(file_id, kind, app_version, platform, device,
                                 process_type, crash_time_ms, signature);
  }
}

std::string VeloRuntime::GetAuthState() const {
  return session_manager_ ? session_manager_->GetStateString()
                          : "uninitialized";
}

std::string VeloRuntime::GetEmojiCatalogJson() const {
  std::optional<std::string> json =
      base::WriteJson(EmojiCatalog::Get().ToValue());
  return json ? *json : std::string("{\"packs\":[]}");
}

std::string VeloRuntime::GetEmojiDisplayText(const std::string& body) const {
  return EmojiCatalog::Get().DisplayText(body);
}

std::string VeloRuntime::GetEmojiToken(const std::string& pack_id,
                                       const std::string& item_id) const {
  return EmojiCatalog::Get().EncodeToken(pack_id, item_id);
}

std::string VeloRuntime::GetStickersJson() const {
  return message_channels_ ? message_channels_->GetStickersJson()
                           : std::string("{\"stickers\":[]}");
}

void VeloRuntime::AddSticker(const std::string& file_id) {
  if (message_channels_) {
    message_channels_->AddSticker(file_id);
  }
}

void VeloRuntime::RemoveSticker(const std::string& file_id) {
  if (message_channels_) {
    message_channels_->RemoveSticker(file_id);
  }
}

void VeloRuntime::JoinVoice(const std::string& channel_id) {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->Join(channel_id);
  }
#else
  (void)channel_id;
#endif
}

void VeloRuntime::LeaveVoice() {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->Leave();
  }
#endif
}

void VeloRuntime::SetVoiceMuted(bool muted) {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->SetMuted(muted);
  }
#else
  (void)muted;
#endif
}

void VeloRuntime::SetVoiceDeafened(bool deafened) {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->SetDeafened(deafened);
  }
#else
  (void)deafened;
#endif
}

void VeloRuntime::SetVoiceAudioInterrupted(bool interrupted) {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->SetAudioInterrupted(interrupted);
  }
#else
  (void)interrupted;
#endif
}

void VeloRuntime::SetParticipantVolume(const std::string& user_id,
                                       double volume) {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->SetParticipantVolume(user_id, volume);
  }
#else
  (void)user_id;
  (void)volume;
#endif
}

void VeloRuntime::ServerMuteVoice(const std::string& target_user_id,
                                  bool muted) {
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->ServerMute(target_user_id, muted);
  }
#else
  (void)target_user_id;
  (void)muted;
#endif
}

std::string VeloRuntime::GetVoiceStateJson() const {
#if defined(VELO_ENABLE_VOICE)
  return voice_state_->voice_manager
             ? voice_state_->voice_manager->GetStateJson()
             : std::string("{}");
#else
  return std::string("{}");
#endif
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
#if defined(VELO_ENABLE_VOICE)
  if (voice_state_->voice_manager) {
    voice_state_->voice_manager->Leave();
  }
#endif
  LOG(INFO) << "[velo] runtime stopped";
  event_dispatcher_.Dispatch("stopped", "");
}

std::string VeloRuntime::Ping(const std::string& message) {
  LOG(INFO) << "[velo] ping: " << message;
  event_dispatcher_.Dispatch("ping", message);
  return "pong:" + message;
}

}  // namespace velo
