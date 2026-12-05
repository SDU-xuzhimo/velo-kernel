// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_MANAGER_H_
#define VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_MANAGER_H_

#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/features/messaging/message.h"
#include "velo/features/messaging/message_channel.h"
#include "velo/features/messaging/user_profile.h"
#include "velo/features/room/channel.h"
#include "velo/features/room/room.h"
#include "velo/features/room/room_manager.h"

namespace velo {

class MessageStore;

// 管理每个 channel_id 对应的 MessageChannel，并把信令消息路由到正确频道。
class MessageChannelManager : public SignalingClient::Handler,
                              public RoomManager::Observer {
 public:
  MessageChannelManager(SignalingClient* signaling,
                        RoomManager* room_manager,
                        SessionProvider* session,
                        EventDispatcher* dispatcher,
                        MessageStore* store);
  MessageChannelManager(const MessageChannelManager&) = delete;
  MessageChannelManager& operator=(const MessageChannelManager&) = delete;
  ~MessageChannelManager() override;

  void OpenChannel(const std::string& channel_id);
  void CloseChannel(const std::string& channel_id);
  void LoadOlderMessages(const std::string& channel_id);
  void SendText(const std::string& body);
  void SendAttachment(const Attachment& attachment);
  void DeleteMessage(const std::string& message_id);
  void ClearAll();

  // 账号级收藏表情同步。
  void SyncStickers();
  void AddSticker(const std::string& file_id);
  void RemoveSticker(const std::string& file_id);
  std::string GetStickersJson() const;

  const std::string& active_channel_id() const { return active_channel_id_; }
  MessageChannel* GetChannel(const std::string& channel_id);

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

  // RoomManager::Observer:
  void OnRoomJoined(const Room& room) override;
  void OnRoomLeft() override;
  void OnChannelsChanged(const std::vector<Channel>& channels) override;
  void OnChannelJoined(const Channel& channel) override;
  void OnChannelLeft(const Channel& channel) override;

 private:
  MessageChannel* EnsureChannel(const Channel& channel);
  void OpenJoinedChannel(const Channel& channel);
  void NotifyOpened(const Channel& channel);
  void NotifyClosed(const std::string& channel_id);
  void HandleChannelActivity(const base::Value::Dict& data);
  void SendChannelRead(const std::string& channel_id, int64_t last_read_seq);
  void MaybeSendReadForActiveChannel();
  void TouchChannel(const std::string& channel_id);
  void EvictChannelsIfNeeded();
  void OnUserProfilesLoaded(std::vector<UserProfile> profiles);
  void ApplyUserProfile(const base::Value::Dict& user);
  void ApplyStickers(const base::Value::List& list);
  void DispatchStickersUpdated();

  struct Sticker {
    Sticker();
    Sticker(const Sticker&);
    Sticker& operator=(const Sticker&);
    ~Sticker();

    std::string id;
    std::string file_id;
    std::string name;
    std::string mime;
    int64_t size_bytes = 0;
    int64_t created_at = 0;
  };
  std::vector<Sticker> stickers_;

  raw_ptr<SignalingClient> signaling_;
  raw_ptr<RoomManager> room_manager_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  raw_ptr<MessageStore> store_;
  // 必须早于 channels_ 声明：MessageChannel 持有指向它的裸指针。
  UserProfileCache profile_cache_;
  std::map<std::string, std::unique_ptr<MessageChannel>> channels_;
  std::map<std::string, int64_t> reported_read_seq_;
  // 最近使用的 MessageChannel，front 最新。
  std::list<std::string> lru_channels_;
  std::string active_channel_id_;
  std::string opened_channel_id_;
  bool joined_once_ = false;
  // 必须是最后一个成员。
  base::WeakPtrFactory<MessageChannelManager> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_MANAGER_H_
