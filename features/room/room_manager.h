// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_ROOM_ROOM_MANAGER_H_
#define VELO_FEATURES_ROOM_ROOM_MANAGER_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/features/room/channel.h"
#include "velo/features/room/room.h"

namespace velo {

// RoomManager 维护默认房间、频道目录与频道成员关系。
// 频道权限、容量和成员数都以服务端下发为准。
class RoomManager : public SignalingClient::Handler,
                    public SignalingClient::Observer {
 public:
  class Observer {
   public:
    virtual ~Observer() = default;
    virtual void OnRoomJoined(const Room& room) = 0;
    virtual void OnRoomLeft() = 0;
    virtual void OnChannelsChanged(const std::vector<Channel>& channels) {}
    virtual void OnChannelJoined(const Channel& channel) {}
    virtual void OnChannelLeft(const Channel& channel) {}
  };

  RoomManager(SignalingClient* signaling, EventDispatcher* dispatcher);
  RoomManager(const RoomManager&) = delete;
  RoomManager& operator=(const RoomManager&) = delete;
  ~RoomManager() override;

  void Join(const std::string& room_id);
  void Leave();
  void RequestChannels();
  void CreateChannel(const std::string& name, ChannelKind kind);
  void JoinChannel(const std::string& channel_id);
  void LeaveChannel(const std::string& channel_id);
  // 离线启动时恢复本地频道目录，不改变服务端状态。
  void RestoreChannels(std::vector<Channel> channels);

  // 收到新消息时更新频道列表里的未读与最后消息快照。
  void ApplyChannelActivity(const std::string& channel_id,
                            const std::string& message_id,
                            const std::string& sender_id,
                            const std::string& sender_name,
                            const std::string& kind,
                            const std::string& preview,
                            int64_t created_at_ms,
                            int64_t server_seq,
                            bool increment_unread);
  // 已读位推进；只允许变大。
  void ApplyChannelRead(const std::string& channel_id, int64_t last_read_seq);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  const Room& current_room() const { return room_; }
  const std::vector<Channel>& channels() const { return channels_; }
  const std::vector<OnlineUser>& online_users() const { return online_users_; }
  const Channel* FindChannel(const std::string& channel_id) const;
  bool joined() const { return joined_; }

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

  // SignalingClient::Observer:
  void OnSignalingStateChanged(SignalingClient::State state) override;

 private:
  void SendJoin();
  void SendList();
  void HandleChannelsList(const base::Value::Dict& data);
  void HandleChannelEvent(const base::Value::Dict& data, bool joined,
                          bool left, bool created);
  void HandlePresenceUpdated(const base::Value::Dict& data);
  void UpsertChannel(const Channel& channel);
  void ClearChannels();
  void ClearPresence();
  void NotifyJoined();
  void NotifyLeft();
  void NotifyChannels();
  void NotifyPresence();
  void NotifyChannelJoined(const Channel& channel);
  void NotifyChannelLeft(const Channel& channel);

  raw_ptr<SignalingClient> signaling_;
  raw_ptr<EventDispatcher> dispatcher_;
  std::vector<raw_ptr<Observer>> observers_;
  Room room_;
  std::vector<Channel> channels_;
  std::vector<OnlineUser> online_users_;
  bool joined_ = false;
};

}  // namespace velo

#endif  // VELO_FEATURES_ROOM_ROOM_MANAGER_H_
