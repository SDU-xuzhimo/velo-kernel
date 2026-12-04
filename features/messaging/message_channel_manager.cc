// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/message_channel_manager.h"

#include "velo/features/messaging/message_store.h"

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

MessageChannelManager::MessageChannelManager(SignalingClient* signaling,
                                             RoomManager* room_manager,
                                             SessionProvider* session,
                                             EventDispatcher* dispatcher,
                                             MessageStore* store)
    : signaling_(signaling),
      room_manager_(room_manager),
      session_(session),
      dispatcher_(dispatcher),
      store_(store) {
  if (room_manager_) {
    room_manager_->AddObserver(this);
  }
}

MessageChannelManager::~MessageChannelManager() {
  if (room_manager_) {
    room_manager_->RemoveObserver(this);
  }
}

void MessageChannelManager::OpenChannel(const std::string& channel_id) {
  if (channel_id.empty() || !room_manager_) {
    return;
  }
  const Channel* channel = room_manager_->FindChannel(channel_id);
  if (!channel || channel->kind != ChannelKind::kText) {
    return;
  }
  if (active_channel_id_ != channel_id) {
    active_channel_id_ = channel_id;
    opened_channel_id_.clear();
  }
  if (channel->joined) {
    // 显式点击必须重新通知 UI；Activity 重建后管理器仍记得已打开，
    // 不能因为 opened_channel_id_ 相同就吞掉这次打开请求。
    MessageChannel* message_channel = EnsureChannel(*channel);
    message_channel->Open();
    message_channel->ReplayMessages();
    opened_channel_id_ = channel->id;
    NotifyOpened(*channel);
  } else {
    room_manager_->JoinChannel(channel_id);
  }
}

void MessageChannelManager::CloseActiveChannel() {
  if (!active_channel_id_.empty()) {
    NotifyClosed(active_channel_id_);
  }
  active_channel_id_.clear();
  opened_channel_id_.clear();
}

void MessageChannelManager::SendText(const std::string& body) {
  if (active_channel_id_.empty()) {
    return;
  }
  MessageChannel* channel = GetChannel(active_channel_id_);
  if (channel) {
    channel->SendText(body);
  }
}

void MessageChannelManager::SendAttachment(const Attachment& attachment) {
  if (active_channel_id_.empty() || attachment.file_id.empty()) {
    return;
  }
  MessageChannel* channel = GetChannel(active_channel_id_);
  if (channel) {
    channel->SendAttachment(attachment);
  }
}

void MessageChannelManager::DeleteMessage(const std::string& message_id) {
  if (active_channel_id_.empty() || message_id.empty()) {
    return;
  }
  MessageChannel* channel = GetChannel(active_channel_id_);
  if (channel) {
    channel->DeleteMessage(message_id);
  }
}

void MessageChannelManager::ClearAll() {
  for (auto& entry : channels_) {
    entry.second->Clear();
  }
  channels_.clear();
  if (!active_channel_id_.empty()) {
    NotifyClosed(active_channel_id_);
  }
  active_channel_id_.clear();
  opened_channel_id_.clear();
}

MessageChannel* MessageChannelManager::GetChannel(
    const std::string& channel_id) {
  auto it = channels_.find(channel_id);
  return it == channels_.end() ? nullptr : it->second.get();
}

void MessageChannelManager::OnSignalingMessage(
    const std::string& type,
    const base::Value::Dict& data) {
  if (type == "user.updated" || type == "users.profiles") {
    auto apply_user = [this](const base::Value::Dict& user) {
      const std::string* id = user.FindString("id");
      if (!id || id->empty()) {
        return;
      }
      const std::string* display_name = user.FindString("display_name");
      const std::string* username = user.FindString("username");
      const std::string* avatar_file_id = user.FindString("avatar_file_id");
      const std::string name =
          display_name && !display_name->empty()
              ? *display_name
              : (username ? *username : std::string());
      const std::string avatar =
          avatar_file_id ? *avatar_file_id : std::string();
      if (store_) {
        store_->UpdateSenderProfile(*id, name, avatar);
      }
      for (auto& entry : channels_) {
        entry.second->ApplySenderProfile(*id, name, avatar);
      }
      base::Value::Dict payload;
      payload.Set("user_id", *id);
      payload.Set("display_name", name);
      payload.Set("avatar_file_id", avatar);
      dispatcher_->Dispatch("chat.sender.updated", WriteJson(payload));
    };

    if (type == "user.updated") {
      const base::Value::Dict* user = data.FindDict("user");
      if (user) {
        apply_user(*user);
      }
    } else if (const base::Value::List* users = data.FindList("users")) {
      for (const base::Value& item : *users) {
        if (const base::Value::Dict* user = item.GetIfDict()) {
          apply_user(*user);
        }
      }
    }
    return;
  }

  if (type == "error") {
    base::Value::Dict payload;
    const std::string* code = data.FindString("code");
    const std::string* message = data.FindString("message");
    const std::string* request_type = data.FindString("request_type");
    const std::string* channel_id = data.FindString("channel_id");
    payload.Set("code", code ? *code : "unknown");
    payload.Set("message", message ? *message : "Signaling error");
    payload.Set("request_type", request_type ? *request_type : "");
    payload.Set("channel_id", channel_id ? *channel_id : "");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
    return;
  }

  const std::string* channel_id = data.FindString("channel_id");
  if (!channel_id) {
    return;
  }
  MessageChannel* channel = GetChannel(*channel_id);
  if (!channel) {
    return;
  }
  channel->OnSignalingMessage(type, data);
}

void MessageChannelManager::OnRoomJoined(const Room& room) {
  if (!room_manager_) {
    return;
  }
  // 重连后把所有已加入的文字频道都打开一次：本地加载会补同步并 flush pending。
  for (const Channel& channel : room_manager_->channels()) {
    if (channel.kind == ChannelKind::kText && channel.joined) {
      MessageChannel* message_channel = EnsureChannel(channel);
      if (message_channel->opened()) {
        message_channel->SyncFromLastSeq();
      } else {
        message_channel->Open();
      }
    }
  }
}

void MessageChannelManager::OnRoomLeft() {
  // 断线不清本地消息；显式退出登录由 VeloRuntime 调用 ClearAll。
}

void MessageChannelManager::OnChannelsChanged(
    const std::vector<Channel>& channels) {
  if (store_ && room_manager_) {
    store_->SaveChannels(room_manager_->current_room().id, channels);
  }
  if (active_channel_id_.empty()) {
    return;
  }
  const Channel* active = nullptr;
  for (const Channel& channel : channels) {
    if (channel.id == active_channel_id_) {
      active = &channel;
      break;
    }
  }
  if (!active) {
    NotifyClosed(active_channel_id_);
    active_channel_id_.clear();
    opened_channel_id_.clear();
    return;
  }
  if (active->joined) {
    OpenJoinedChannel(*active);
  }
}

void MessageChannelManager::OnChannelJoined(const Channel& channel) {
  if (channel.id == active_channel_id_) {
    OpenJoinedChannel(channel);
  }
}

void MessageChannelManager::OnChannelLeft(const Channel& channel) {
  auto it = channels_.find(channel.id);
  if (it != channels_.end()) {
    it->second->Clear();
    channels_.erase(it);
  }
  if (channel.id == active_channel_id_) {
    NotifyClosed(channel.id);
    active_channel_id_.clear();
    opened_channel_id_.clear();
  }
}

MessageChannel* MessageChannelManager::EnsureChannel(const Channel& channel) {
  auto it = channels_.find(channel.id);
  if (it != channels_.end()) {
    if (it->second->room_id() != channel.room_id ||
        it->second->domain_id() != channel.domain_id) {
      channels_.erase(it);
    } else {
      return it->second.get();
    }
  }
  auto inserted = channels_.emplace(
      channel.id,
      std::make_unique<MessageChannel>(signaling_, session_, dispatcher_, store_,
                                       channel.id, channel.room_id,
                                       channel.domain_id));
  return inserted.first->second.get();
}

void MessageChannelManager::OpenJoinedChannel(const Channel& channel) {
  MessageChannel* message_channel = EnsureChannel(channel);
  message_channel->Open();
  if (opened_channel_id_ != channel.id) {
    opened_channel_id_ = channel.id;
    NotifyOpened(channel);
  }
}

void MessageChannelManager::NotifyOpened(const Channel& channel) {
  base::Value::Dict payload;
  payload.Set("channel", ChannelToValue(channel));
  dispatcher_->Dispatch("chat.channel.opened", WriteJson(payload));
}

void MessageChannelManager::NotifyClosed(const std::string& channel_id) {
  base::Value::Dict payload;
  payload.Set("channel_id", channel_id);
  dispatcher_->Dispatch("chat.channel.closed", WriteJson(payload));
}

}  // namespace velo
