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

class AudioDeviceFactory;
class AuthClient;
class DownloadManager;
class DownloadStore;
class DownloadTransport;
class HttpTransport;
class MessageChannelManager;
class MessageStore;
class RoomManager;
class SignalingClient;
class SignalingMessageRouter;
class SupportClient;
class UploadManager;
class UploadStore;
class UploadTransport;
class VoiceRoomManager;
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
#if defined(VELO_ENABLE_VOICE)
  void InitializeVoice(std::unique_ptr<AudioDeviceFactory> factory);
#endif
  void InitializeMessageStore(std::unique_ptr<MessageStore> store);
  void InitializeUpload(std::unique_ptr<UploadTransport> transport,
                        std::unique_ptr<UploadStore> store,
                        std::string base_url);
  void InitializeDownload(std::unique_ptr<DownloadTransport> transport,
                          std::unique_ptr<DownloadStore> store,
                          std::string base_url,
                          std::string cache_dir);
  SessionManager* session_manager() { return session_manager_.get(); }
  SignalingClient* signaling_client() { return signaling_client_.get(); }
  RoomManager* room_manager() { return room_manager_.get(); }
  MessageChannelManager* message_channels() { return message_channels_.get(); }
  std::string GetAuthState() const;
  // 内置表情目录与 token 解析；由 Android/Windows 平台 UI 调用。
  std::string GetEmojiCatalogJson() const;
  std::string GetEmojiDisplayText(const std::string& body) const;
  std::string GetEmojiToken(const std::string& pack_id,
                            const std::string& item_id) const;
  // 账号级收藏表情。
  std::string GetStickersJson() const;
  void AddSticker(const std::string& file_id);
  void RemoveSticker(const std::string& file_id);

  // 语音房：媒体由 WebRTC + mediasoup 负责，频道/成员关系仍走信令。
  void JoinVoice(const std::string& channel_id);
  void LeaveVoice();
  void SetVoiceMuted(bool muted);
  void SetVoiceDeafened(bool deafened);
  void SetVoiceAudioInterrupted(bool interrupted);
  void SetParticipantVolume(const std::string& user_id, double volume);
  void ServerMuteVoice(const std::string& target_user_id, bool muted);
  std::string GetVoiceStateJson() const;

  // 平台网络/前台状态。
  void SetNetworkAvailable(bool available);
  void OnAppForeground();

  // 打开文字频道（服务端 join 后由 chat.channel.opened 通知 UI）。
  void OpenChannel(const std::string& channel_id);
  void CloseChannel(const std::string& channel_id);
  void LoadOlderMessages(const std::string& channel_id);
  void CreateChannel(const std::string& name, const std::string& kind);

  // 调试/早期联调用：向当前文字频道发送文本。
  void SendChatMessage(const std::string& body);
  void SendChatAttachment(const std::string& file_id,
                          const std::string& kind,
                          const std::string& name,
                          const std::string& mime,
                          int64_t size_bytes,
                          bool sticker);
  void DeleteMessage(const std::string& message_id);
  void UpdateProfile(const std::string& display_name,
                     const std::string& avatar_file_id);
  void SubmitSupportLog(const std::string& file_id,
                        const std::string& app_version,
                        const std::string& platform,
                        const std::string& note);
  void SubmitSupportCrash(const std::string& file_id,
                          const std::string& kind,
                          const std::string& app_version,
                          const std::string& platform,
                          const std::string& device,
                          const std::string& process_type,
                          int64_t crash_time_ms,
                          const std::string& signature);
  uint64_t StartUpload(const std::string& file_path,
                       const std::string& display_name,
                       const std::string& mime,
                       const std::string& sha256,
                       int64_t size_bytes);
  void RetryUpload(uint64_t upload_id);
  void CancelUpload(uint64_t upload_id);
  uint64_t StartDownload(const std::string& file_id,
                         const std::string& content_url,
                         const std::string& display_name,
                         const std::string& mime,
                         const std::string& kind,
                         const std::string& sha256,
                         int64_t size_bytes,
                         const std::string& destination_path,
                         bool cache);
  uint64_t StartCachedDownload(const std::string& file_id);
  uint64_t StartCachedDownload(const std::string& file_id,
                               const std::string& variant);
  void RetryDownload(uint64_t download_id);
  void ClearDownloadCache();
  void CancelDownload(uint64_t download_id);

  // SessionManager::Observer:
  void OnAuthStateChanged(AuthState state) override;

  // Minimal Java<->C++ round trip used by the bubble skeleton.
  std::string Ping(const std::string& message);

  EventDispatcher& event_dispatcher() { return event_dispatcher_; }

 private:
  // Kept out of line so the public class layout does not depend on whether
  // voice is compiled into a particular target.
  struct VoiceState;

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
  std::unique_ptr<SupportClient> support_client_;
  std::unique_ptr<MessageStore> message_store_;
  std::unique_ptr<UploadStore> upload_store_;
  std::unique_ptr<UploadTransport> upload_transport_;
  std::unique_ptr<UploadManager> upload_manager_;
  std::unique_ptr<DownloadStore> download_store_;
  std::unique_ptr<DownloadTransport> download_transport_;
  std::unique_ptr<DownloadManager> download_manager_;
  std::unique_ptr<WebSocketTransport> signaling_transport_;
  std::unique_ptr<SignalingClient> signaling_client_;
  std::unique_ptr<RoomManager> room_manager_;
  std::unique_ptr<MessageChannelManager> message_channels_;
  std::unique_ptr<VoiceState> voice_state_;
  // 路由器最后声明，析构时先于 handler 销毁。
  std::unique_ptr<SignalingMessageRouter> signaling_router_;
  // 必须是最后一个成员。
  base::WeakPtrFactory<VeloRuntime> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_APP_RUNTIME_VELO_RUNTIME_H_
