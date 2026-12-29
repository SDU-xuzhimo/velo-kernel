// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/room/room_manager.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/json/json_writer.h"

namespace velo {

namespace {

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

}  // namespace

RoomManager::RoomManager(SignalingClient* signaling, EventDispatcher* dispatcher)
    : signaling_(signaling), dispatcher_(dispatcher) {}

RoomManager::~RoomManager() = default;

void RoomManager::Join(const std::string& room_id) {
  if (room_id.empty()) {
    return;
  }
  if (joined_ && room_.id == room_id) {
    return;
  }
  if (joined_) {
    Leave();
  }
  if (room_.id != room_id) {
    room_.name = room_id;
    room_.domain_id.clear();
    ClearChannels();
  }
  room_.id = room_id;
  joined_ = false;
  if (signaling_ && signaling_->state() == SignalingClient::State::kReady) {
    SendJoin();
  }
}

void RoomManager::Leave() {
  if (signaling_ && joined_ &&
      signaling_->state() == SignalingClient::State::kReady) {
    base::Value::Dict data;
    data.Set("room_id", room_.id);
    signaling_->SendMessage("room.leave", std::move(data));
  }
  joined_ = false;
  ClearChannels();
  NotifyLeft();
}

void RoomManager::RequestChannels() {
  SendList();
}

void RoomManager::CreateChannel(const std::string& name, ChannelKind kind) {
  if (!signaling_ || name.empty()) {
    return;
  }
  if (signaling_->state() != SignalingClient::State::kReady) {
    base::Value::Dict payload;
    payload.Set("code", "network_error");
    payload.Set("message", "Not connected to server");
    payload.Set("request_type", "channel.create");
    payload.Set("channel_id", "");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
    return;
  }
  if (!joined_) {
    base::Value::Dict payload;
    payload.Set("code", "invalid_room");
    payload.Set("message", "Room not joined");
    payload.Set("request_type", "channel.create");
    payload.Set("channel_id", "");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_.id);
  data.Set("name", name);
  data.Set("kind", ChannelKindToString(kind));
  signaling_->SendMessage("channel.create", std::move(data));
}

void RoomManager::JoinChannel(const std::string& channel_id) {
  if (!joined_ || channel_id.empty() || !signaling_) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_.id);
  data.Set("channel_id", channel_id);
  signaling_->SendMessage("channel.join", std::move(data));
}

void RoomManager::LeaveChannel(const std::string& channel_id) {
  if (!joined_ || channel_id.empty() || !signaling_) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_.id);
  data.Set("channel_id", channel_id);
  signaling_->SendMessage("channel.leave", std::move(data));
}

void RoomManager::RestoreChannels(std::vector<Channel> channels) {
  channels_ = std::move(channels);
  if (room_.domain_id.empty()) {
    for (const Channel& channel : channels_) {
      if (!channel.domain_id.empty()) {
        room_.domain_id = channel.domain_id;
        break;
      }
    }
  }
  NotifyChannels();
}

void RoomManager::ApplyChannelActivity(const std::string& channel_id,
                                       const std::string& message_id,
                                       const std::string& sender_id,
                                       const std::string& sender_name,
                                       const std::string& kind,
                                       const std::string& preview,
                                       int64_t created_at_ms,
                                       int64_t server_seq,
                                       bool increment_unread) {
  for (Channel& channel : channels_) {
    if (channel.id != channel_id) {
      continue;
    }
    channel.last_message_id = message_id;
    channel.last_message_seq = server_seq;
    channel.last_message_sender_id = sender_id;
    channel.last_message_sender_name = sender_name;
    channel.last_message_kind = kind;
    channel.last_message_preview = preview;
    channel.last_message_at_ms = created_at_ms;
    if (increment_unread) {
      ++channel.unread_count;
    }
    NotifyChannels();
    return;
  }
}

void RoomManager::ApplyChannelRead(const std::string& channel_id,
                                   int64_t last_read_seq) {
  for (Channel& channel : channels_) {
    if (channel.id != channel_id) {
      continue;
    }
    if (last_read_seq > channel.last_read_seq) {
      channel.last_read_seq = last_read_seq;
    }
    channel.unread_count = 0;
    channel.mention_count = 0;
    NotifyChannels();
    return;
  }
}

void RoomManager::AddObserver(Observer* observer) {
  if (observer &&
      std::find(observers_.begin(), observers_.end(), observer) ==
          observers_.end()) {
    observers_.push_back(observer);
  }
}

void RoomManager::RemoveObserver(Observer* observer) {
  observers_.erase(std::remove(observers_.begin(), observers_.end(), observer),
                   observers_.end());
}

const Channel* RoomManager::FindChannel(const std::string& channel_id) const {
  for (const Channel& channel : channels_) {
    if (channel.id == channel_id) {
      return &channel;
    }
  }
  return nullptr;
}

void RoomManager::OnSignalingMessage(const std::string& type,
                                     const base::Value::Dict& data) {
  if (type == "room.joined") {
    const std::string* room_id = data.FindString("room_id");
    if (room_id && room_.id != *room_id) {
      ClearChannels();
      room_.id = *room_id;
    }
    if (const std::string* domain_id = data.FindString("domain_id")) {
      room_.domain_id = *domain_id;
    }
    if (const std::string* room_name = data.FindString("room_name")) {
      room_.name = *room_name;
    } else if (room_.name.empty()) {
      room_.name = room_.id;
    }
    joined_ = true;
    NotifyJoined();
    SendList();
  } else if (type == "room.left") {
    joined_ = false;
    ClearChannels();
    ClearPresence();
    NotifyLeft();
    NotifyPresence();
  } else if (type == "presence.updated") {
    HandlePresenceUpdated(data);
  } else if (type == "channels.list") {
    HandleChannelsList(data);
  } else if (type == "channel.created") {
    HandleChannelEvent(data, /*joined=*/true, /*left=*/false,
                       /*created=*/true);
  } else if (type == "channel.updated") {
    HandleChannelEvent(data, /*joined=*/false, /*left=*/false,
                       /*created=*/false);
  } else if (type == "channel.joined") {
    HandleChannelEvent(data, /*joined=*/true, /*left=*/false,
                       /*created=*/false);
  } else if (type == "channel.left") {
    HandleChannelEvent(data, /*joined=*/false, /*left=*/true,
                       /*created=*/false);
  }
}

void RoomManager::OnSignalingStateChanged(SignalingClient::State state) {
  if (state == SignalingClient::State::kReady) {
    if (!joined_ && !room_.id.empty()) {
      SendJoin();
    }
  } else if (state == SignalingClient::State::kDisconnected) {
    // 断线时保留本地频道缓存，离线仍可打开已加入的频道查看历史。
    if (joined_) {
      joined_ = false;
      NotifyLeft();
    }
    if (!online_users_.empty()) {
      ClearPresence();
      NotifyPresence();
    }
  }
}

void RoomManager::SendJoin() {
  if (!signaling_ || room_.id.empty()) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_.id);
  signaling_->SendMessage("room.join", std::move(data));
}

void RoomManager::SendList() {
  if (!signaling_ || !joined_ || room_.id.empty()) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_.id);
  signaling_->SendMessage("channels.list", std::move(data));
}

void RoomManager::HandleChannelsList(const base::Value::Dict& data) {
  if (const std::string* domain_id = data.FindString("domain_id")) {
    room_.domain_id = *domain_id;
  }
  channels_.clear();
  const base::Value::List* list = data.FindList("channels");
  if (list) {
    for (const base::Value& item : *list) {
      const base::Value::Dict* dict = item.GetIfDict();
      Channel channel;
      if (dict && ChannelFromValue(*dict, &channel)) {
        channels_.push_back(std::move(channel));
      }
    }
  }
  NotifyChannels();
}

void RoomManager::HandleChannelEvent(const base::Value::Dict& data,
                                     bool joined,
                                     bool left,
                                     bool created) {
  const base::Value::Dict* dict = data.FindDict("channel");
  if (!dict) {
    return;
  }
  Channel channel;
  if (!ChannelFromValue(*dict, &channel)) {
    return;
  }
  UpsertChannel(channel);
  NotifyChannels();

  if (created) {
    base::Value::Dict payload;
    payload.Set("channel", ChannelToValue(channel));
    dispatcher_->Dispatch("room.channel.created", WriteJson(payload));
  }
  if (joined && channel.joined) {
    NotifyChannelJoined(channel);
  } else if (left) {
    NotifyChannelLeft(channel);
  }
}

void RoomManager::UpsertChannel(const Channel& channel) {
  for (Channel& existing : channels_) {
    if (existing.id == channel.id) {
      existing = channel;
      return;
    }
  }
  channels_.push_back(channel);
}

void RoomManager::ClearChannels() {
  channels_.clear();
}

void RoomManager::ClearPresence() {
  online_users_.clear();
}

void RoomManager::HandlePresenceUpdated(const base::Value::Dict& data) {
  std::vector<OnlineUser> users;
  if (const base::Value::List* list = data.FindList("users")) {
    for (const base::Value& item : *list) {
      const base::Value::Dict* dict = item.GetIfDict();
      if (!dict) {
        continue;
      }
      OnlineUser user;
      if (const std::string* id = dict->FindString("id")) {
        user.id = *id;
      }
      if (user.id.empty()) {
        continue;
      }
      if (const std::string* username = dict->FindString("username")) {
        user.username = *username;
      }
      if (const std::string* display_name = dict->FindString("display_name")) {
        user.display_name = *display_name;
      }
      if (const std::string* avatar_file_id =
              dict->FindString("avatar_file_id")) {
        user.avatar_file_id = *avatar_file_id;
      }
      users.push_back(std::move(user));
    }
  }
  online_users_ = std::move(users);
  NotifyPresence();
}

void RoomManager::NotifyPresence() {
  base::Value::List list;
  for (const OnlineUser& user : online_users_) {
    list.Append(OnlineUserToValue(user));
  }
  base::Value::Dict payload;
  payload.Set("room_id", room_.id);
  payload.Set("users", std::move(list));
  dispatcher_->Dispatch("room.presence", WriteJson(payload));
}

void RoomManager::NotifyJoined() {
  base::Value::Dict payload;
  payload.Set("joined", true);
  payload.Set("domain_id", room_.domain_id);
  payload.Set("room_id", room_.id);
  payload.Set("room_name", room_.name);
  dispatcher_->Dispatch("room.state", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnRoomJoined(room_);
  }
}

void RoomManager::NotifyLeft() {
  base::Value::Dict payload;
  payload.Set("joined", false);
  payload.Set("domain_id", room_.domain_id);
  payload.Set("room_id", room_.id);
  dispatcher_->Dispatch("room.state", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnRoomLeft();
  }
}

void RoomManager::NotifyChannels() {
  base::Value::Dict payload;
  payload.Set("domain_id", room_.domain_id);
  payload.Set("room_id", room_.id);
  base::Value::List list;
  for (const Channel& channel : channels_) {
    list.Append(ChannelToValue(channel));
  }
  payload.Set("channels", std::move(list));
  dispatcher_->Dispatch("room.channels", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnChannelsChanged(channels_);
  }
}

void RoomManager::NotifyChannelJoined(const Channel& channel) {
  base::Value::Dict payload;
  payload.Set("joined", true);
  payload.Set("channel", ChannelToValue(channel));
  dispatcher_->Dispatch("channel.state", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnChannelJoined(channel);
  }
}

void RoomManager::NotifyChannelLeft(const Channel& channel) {
  base::Value::Dict payload;
  payload.Set("joined", false);
  payload.Set("channel", ChannelToValue(channel));
  dispatcher_->Dispatch("channel.state", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnChannelLeft(channel);
  }
}

}  // namespace velo
