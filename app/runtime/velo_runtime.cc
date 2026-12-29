// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/app/runtime/velo_runtime.h"

#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "velo/app/session/session_manager.h"
#include "velo/core/services/auth/auth_client.h"
#include "velo/core/services/net/download_transport.h"
#include "velo/core/services/net/http_transport.h"
#include "velo/core/services/net/upload_transport.h"
#include "velo/core/services/net/websocket_transport.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/core/services/signaling/signaling_message_router.h"
#include "velo/core/services/voice/voice_controller.h"
#include "velo/features/download/download_manager.h"
#include "velo/features/download/download_store.h"
#include "velo/features/messaging/emoji.h"
#include "velo/features/messaging/message_channel_manager.h"
#include "velo/features/messaging/message_store.h"
#include "velo/features/room/channel.h"
#include "velo/features/room/room_manager.h"
#include "velo/features/support/support_client.h"
#include "velo/features/upload/upload_manager.h"
#include "velo/features/upload/upload_store.h"

namespace velo {

VeloRuntimeConfig::VeloRuntimeConfig() = default;
VeloRuntimeConfig::VeloRuntimeConfig(const VeloRuntimeConfig&) = default;
VeloRuntimeConfig& VeloRuntimeConfig::operator=(const VeloRuntimeConfig&) =
    default;
VeloRuntimeConfig::VeloRuntimeConfig(VeloRuntimeConfig&&) = default;
VeloRuntimeConfig& VeloRuntimeConfig::operator=(VeloRuntimeConfig&&) = default;
VeloRuntimeConfig::~VeloRuntimeConfig() = default;

VeloRuntimeDependencies::VeloRuntimeDependencies() = default;
VeloRuntimeDependencies::VeloRuntimeDependencies(VeloRuntimeDependencies&&) =
    default;
VeloRuntimeDependencies& VeloRuntimeDependencies::operator=(
    VeloRuntimeDependencies&&) = default;
VeloRuntimeDependencies::~VeloRuntimeDependencies() = default;

VeloRuntime::VeloRuntime(VeloRuntimeConfig config,
                         VeloRuntimeDependencies dependencies)
    : config_(std::move(config)),
      event_dispatcher_(std::move(dependencies.event_dispatcher)),
      http_transport_(std::move(dependencies.http_transport)),
      token_store_(std::move(dependencies.token_store)),
      message_store_(std::move(dependencies.message_store)),
      upload_store_(std::move(dependencies.upload_store)),
      upload_transport_(std::move(dependencies.upload_transport)),
      download_store_(std::move(dependencies.download_store)),
      download_transport_(std::move(dependencies.download_transport)),
      signaling_transport_(std::move(dependencies.signaling_transport)),
      voice_module_factory_(std::move(dependencies.voice_module_factory)) {
  if (!event_dispatcher_) {
    event_dispatcher_ = std::make_unique<EventDispatcher>();
  }
  if (config_.room_id.empty()) {
    config_.room_id = "room-main";
  }

  if (http_transport_ && token_store_) {
    auth_client_ = std::make_unique<AuthClient>(http_transport_.get(),
                                                config_.base_url);
    session_manager_ = std::make_unique<SessionManager>(
        auth_client_.get(), token_store_.get(), event_dispatcher_.get());
    support_client_ = std::make_unique<SupportClient>(
        http_transport_.get(), session_manager_.get(), event_dispatcher_.get(),
        config_.base_url);
  }

  if (message_store_) {
    message_store_->Initialize(base::BindOnce([](bool ok) {
      if (!ok) {
        LOG(WARNING) << "[velo.store] message persistence unavailable";
      }
    }));
  }
  if (upload_store_) {
    upload_store_->Initialize(base::BindOnce([](bool) {}));
  }
  if (session_manager_ && http_transport_ && upload_transport_) {
    upload_manager_ = std::make_unique<UploadManager>(
        http_transport_.get(), upload_transport_.get(), session_manager_.get(),
        event_dispatcher_.get(), upload_store_.get(), config_.base_url);
  }
  if (download_store_) {
    download_store_->Initialize(base::BindOnce([](bool) {}));
  }
  if (session_manager_ && http_transport_ && download_transport_) {
    DownloadOptions options;
    options.cache_dir = config_.download_cache_dir;
    download_manager_ = std::make_unique<DownloadManager>(
        http_transport_.get(), download_transport_.get(),
        session_manager_.get(), event_dispatcher_.get(), download_store_.get(),
        config_.base_url, std::move(options));
  }

  if (!session_manager_ || !signaling_transport_) {
    return;
  }
  auth_cleanup_done_ = false;
  signaling_client_ = std::make_unique<SignalingClient>(
      signaling_transport_.get(), session_manager_.get(),
      event_dispatcher_.get(), config_.signaling_url);
  room_manager_ = std::make_unique<RoomManager>(
      signaling_client_.get(), event_dispatcher_.get());
  message_channels_ = std::make_unique<MessageChannelManager>(
      signaling_client_.get(), room_manager_.get(), session_manager_.get(),
      event_dispatcher_.get(), message_store_.get());
  if (voice_module_factory_) {
    voice_controller_ = voice_module_factory_->Create(
        signaling_client_.get(), event_dispatcher_.get(), room_manager_.get());
  }

  signaling_router_ = std::make_unique<SignalingMessageRouter>();
  signaling_router_->RegisterHandler("room.joined", room_manager_.get());
  signaling_router_->RegisterHandler("room.left", room_manager_.get());
  signaling_router_->RegisterHandler("presence.updated", room_manager_.get());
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
  if (voice_controller_) {
    VoiceController* voice = voice_controller_.get();
    signaling_router_->RegisterHandler("voice.joined", voice);
    signaling_router_->RegisterHandler("voice.resumed", voice);
    signaling_router_->RegisterHandler("voice.transport-created", voice);
    signaling_router_->RegisterHandler("voice.transport-connected", voice);
    signaling_router_->RegisterHandler("voice.produced", voice);
    signaling_router_->RegisterHandler("voice.consumed", voice);
    signaling_router_->RegisterHandler("voice.consumer-resumed", voice);
    signaling_router_->RegisterHandler("voice.new-producer", voice);
    signaling_router_->RegisterHandler("voice.state", voice);
    signaling_router_->RegisterHandler("voice.peer-left", voice);
    signaling_router_->RegisterHandler("voice.speaking-state", voice);
    signaling_router_->RegisterHandler("voice.server-muted", voice);
    signaling_router_->RegisterHandler("voice.left", voice);
    signaling_router_->RegisterHandler("voice.error", voice);
  }

  signaling_client_->SetHandler(signaling_router_.get());
  signaling_client_->AddObserver(room_manager_.get());
  session_manager_->set_observer(this);
  room_manager_->Join(config_.room_id);
}

VeloRuntime::~VeloRuntime() {
  if (signaling_client_) {
    signaling_client_->ClearObservers();
    signaling_client_->SetHandler(nullptr);
  }
}

std::unique_ptr<VeloRuntime> CreateVeloRuntime(
    VeloRuntimeConfig config,
    VeloRuntimeDependencies dependencies) {
  return std::make_unique<VeloRuntime>(std::move(config),
                                       std::move(dependencies));
}

std::string VeloRuntime::GetState() const {
  return running_ ? "running" : "stopped";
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
      if (voice_controller_) {
        voice_controller_->Leave();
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
      if (voice_controller_) {
        voice_controller_->Leave();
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

void VeloRuntime::RestoreSession() {
  if (session_manager_) {
    session_manager_->Restore();
  }
}

void VeloRuntime::Login(const std::string& username,
                        const std::string& password,
                        const Device& device) {
  if (session_manager_) {
    session_manager_->Login(username, password, device);
  }
}

void VeloRuntime::Register(const std::string& username,
                           const std::string& password,
                           const Device& device) {
  if (session_manager_) {
    session_manager_->Register(username, password, device);
  }
}

void VeloRuntime::Logout() {
  if (session_manager_) {
    session_manager_->Logout();
  }
}

void VeloRuntime::LoadSessions() {
  if (session_manager_) {
    session_manager_->LoadSessions();
  }
}

void VeloRuntime::RevokeSession(const std::string& session_id) {
  if (session_manager_) {
    session_manager_->RevokeSession(session_id);
  }
}

void VeloRuntime::LogoutAll() {
  if (session_manager_) {
    session_manager_->LogoutAll();
  }
}

void VeloRuntime::ChangePassword(const std::string& old_password,
                                 const std::string& new_password) {
  if (session_manager_) {
    session_manager_->ChangePassword(old_password, new_password);
  }
}

std::optional<User> VeloRuntime::current_user() const {
  if (!session_manager_) {
    return std::nullopt;
  }
  return session_manager_->user();
}

bool VeloRuntime::has_room() const {
  return room_manager_ != nullptr;
}

bool VeloRuntime::room_joined() const {
  return room_manager_ && room_manager_->joined();
}

Room VeloRuntime::current_room() const {
  return room_manager_ ? room_manager_->current_room() : Room();
}

std::vector<Channel> VeloRuntime::channels() const {
  return room_manager_ ? room_manager_->channels() : std::vector<Channel>();
}

std::vector<OnlineUser> VeloRuntime::online_users() const {
  return room_manager_ ? room_manager_->online_users()
                       : std::vector<OnlineUser>();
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
  if (voice_controller_) {
    voice_controller_->Join(channel_id);
  }
}

void VeloRuntime::LeaveVoice() {
  if (voice_controller_) {
    voice_controller_->Leave();
  }
}

void VeloRuntime::SetVoiceMuted(bool muted) {
  if (voice_controller_) {
    voice_controller_->SetMuted(muted);
  }
}

void VeloRuntime::SetVoiceDeafened(bool deafened) {
  if (voice_controller_) {
    voice_controller_->SetDeafened(deafened);
  }
}

void VeloRuntime::SetVoiceInputVolume(double volume) {
  if (voice_controller_) {
    voice_controller_->SetInputVolume(volume);
  }
}

void VeloRuntime::SetVoiceOutputVolume(double volume) {
  if (voice_controller_) {
    voice_controller_->SetOutputVolume(volume);
  }
}

void VeloRuntime::SetVoiceAudioInterrupted(bool interrupted) {
  if (voice_controller_) {
    voice_controller_->SetAudioInterrupted(interrupted);
  }
}

void VeloRuntime::SetParticipantVolume(const std::string& user_id,
                                       double volume) {
  if (voice_controller_) {
    voice_controller_->SetParticipantVolume(user_id, volume);
  }
}

void VeloRuntime::ServerMuteVoice(const std::string& target_user_id,
                                  bool muted) {
  if (voice_controller_) {
    voice_controller_->ServerMute(target_user_id, muted);
  }
}

std::string VeloRuntime::GetVoiceStateJson() const {
  return voice_controller_ ? voice_controller_->GetStateJson()
                           : std::string("{}");
}

void VeloRuntime::Start() {
  if (running_) {
    return;
  }
  running_ = true;
  LOG(INFO) << "[velo] runtime started";
  RestoreCachedChannels();
  event_dispatcher_->Dispatch("started", "");
}

void VeloRuntime::RestoreCachedChannels() {
  if (!message_store_ || !room_manager_) {
    return;
  }
  message_store_->LoadChannels(
      config_.room_id,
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
  if (voice_controller_) {
    voice_controller_->Leave();
  }
  LOG(INFO) << "[velo] runtime stopped";
  event_dispatcher_->Dispatch("stopped", "");
}

std::string VeloRuntime::Ping(const std::string& message) {
  LOG(INFO) << "[velo] ping: " << message;
  event_dispatcher_->Dispatch("ping", message);
  return "pong:" + message;
}

}  // namespace velo
