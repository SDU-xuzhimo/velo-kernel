// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/message_channel_manager.h"

#include "velo/features/messaging/message_store.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/time/time.h"
#include "velo/features/messaging/emoji.h"

namespace velo {

namespace {

// 最多保留几个已打开的频道消息对象；active 频道不会被淘汰。
constexpr size_t kMaxRetainedMessageChannels = 6;
// 频道关闭后只保留最近 200 条消息，其余从内存释放。
constexpr size_t kMaxInactiveMessages = 200;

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
  if (store_) {
    store_->LoadUserProfiles(
        base::BindOnce(&MessageChannelManager::OnUserProfilesLoaded,
                       weak_factory_.GetWeakPtr()));
    store_->LoadUserStickers(
        base::BindOnce(&MessageChannelManager::OnStickersLoaded,
                       weak_factory_.GetWeakPtr()));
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
    TouchChannel(channel->id);
    if (!message_channel->opened()) {
      message_channel->Open();
    } else if (channel->last_message_seq > message_channel->last_seq()) {
      // 频道对象还在，但关闭期间可能漏了消息；重新打开时先补缺口。
      message_channel->SyncFromLastSeq();
    }
    message_channel->ReplayMessages();
    opened_channel_id_ = channel->id;
    NotifyOpened(*channel);
    MaybeSendReadForActiveChannel();
    EvictChannelsIfNeeded();
  } else {
    room_manager_->JoinChannel(channel_id);
  }
}

void MessageChannelManager::CloseChannel(const std::string& channel_id) {
  // 旧页面可能在新页面打开后才销毁；只允许关闭自己打开的频道，
  // 否则会把当前 active 频道误关掉。
  if (channel_id.empty() || active_channel_id_ != channel_id) {
    return;
  }
  MessageChannel* channel = GetChannel(active_channel_id_);
  if (channel) {
    channel->TrimMessages(kMaxInactiveMessages);
  }
  TouchChannel(active_channel_id_);
  NotifyClosed(active_channel_id_);
  active_channel_id_.clear();
  opened_channel_id_.clear();
  EvictChannelsIfNeeded();
}

void MessageChannelManager::LoadOlderMessages(
    const std::string& channel_id) {
  MessageChannel* channel = GetChannel(channel_id);
  if (channel) {
    channel->LoadOlderHistory();
  }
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
  reported_read_seq_.clear();
  lru_channels_.clear();
  profile_cache_.Clear();
  stickers_.clear();
  stickers_server_loaded_ = false;
  joined_once_ = false;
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
  if (type == "stickers.list" || type == "stickers.updated") {
    if (const base::Value::List* list = data.FindList("stickers")) {
      ApplyStickers(*list);
    }
    return;
  }

  if (type == "user.updated" || type == "users.profiles") {
    std::vector<std::string> received_ids;
    if (type == "user.updated") {
      const base::Value::Dict* user = data.FindDict("user");
      if (user) {
        if (const std::string* id = user->FindString("id");
            id && !id->empty()) {
          received_ids.push_back(*id);
        }
        ApplyUserProfile(*user);
      }
    } else if (const base::Value::List* users = data.FindList("users")) {
      for (const base::Value& item : *users) {
        const base::Value::Dict* user = item.GetIfDict();
        if (!user) {
          continue;
        }
        if (const std::string* id = user->FindString("id");
            id && !id->empty()) {
          received_ids.push_back(*id);
        }
        ApplyUserProfile(*user);
      }
    }
    if (!received_ids.empty()) {
      for (auto& entry : channels_) {
        entry.second->OnSenderProfilesReceived(received_ids);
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
    if (request_type && *request_type == "users.profiles") {
      for (auto& entry : channels_) {
        entry.second->ClearProfileRequests();
      }
    }
    payload.Set("code", code ? *code : "unknown");
    payload.Set("message", message ? *message : "Signaling error");
    payload.Set("request_type", request_type ? *request_type : "");
    payload.Set("channel_id", channel_id ? *channel_id : "");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
    return;
  }

  if (type == "channel.read") {
    const std::string* channel_id = data.FindString("channel_id");
    std::optional<double> last_read_seq = data.FindDouble("last_read_seq");
    if (!channel_id || !last_read_seq || !room_manager_) {
      return;
    }
    const int64_t seq = static_cast<int64_t>(*last_read_seq);
    auto it = reported_read_seq_.find(*channel_id);
    if (it == reported_read_seq_.end() || seq > it->second) {
      reported_read_seq_[*channel_id] = seq;
    }
    room_manager_->ApplyChannelRead(*channel_id, seq);
    base::Value::Dict payload;
    payload.Set("channel_id", *channel_id);
    payload.Set("last_read_seq", static_cast<double>(seq));
    dispatcher_->Dispatch("chat.channel.read", WriteJson(payload));
    return;
  }

  if (type == "msg.new") {
    HandleChannelActivity(data);
  }

  const std::string* channel_id = data.FindString("channel_id");
  if (!channel_id) {
    return;
  }
  MessageChannel* channel = GetChannel(*channel_id);
  if (!channel) {
    return;
  }
  if (type == "msg.new" || type == "msg.history") {
    TouchChannel(*channel_id);
  }
  channel->OnSignalingMessage(type, data);
  if ((type == "msg.new" || type == "msg.history") &&
      *channel_id == active_channel_id_) {
    MaybeSendReadForActiveChannel();
  }
}

void MessageChannelManager::ApplyUserProfile(const base::Value::Dict& user) {
  const std::string* id = user.FindString("id");
  if (!id || id->empty()) {
    return;
  }
  const std::string* display_name = user.FindString("display_name");
  const std::string* username = user.FindString("username");
  const std::string* avatar_file_id = user.FindString("avatar_file_id");

  UserProfile incoming;
  incoming.user_id = *id;
  incoming.display_name = display_name && !display_name->empty()
                              ? *display_name
                              : (username ? *username : std::string());
  incoming.avatar_file_id = avatar_file_id ? *avatar_file_id : std::string();
  if (std::optional<double> version = user.FindDouble("profile_updated_at")) {
    incoming.profile_updated_at = static_cast<int64_t>(*version);
  }

  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  const bool profile_changed =
      profile_cache_.Upsert(std::move(incoming), now_ms);
  const UserProfile* cached = profile_cache_.Find(*id);
  if (!cached) {
    return;
  }
  if (store_) {
    // last_checked_at 也要落盘，避免冷启动后立刻重复请求。
    store_->UpsertUserProfile(*cached);
  }

  // 即使资料版本没变，也修复本地消息里可能过期的 sender 快照。
  bool messages_changed = false;
  for (auto& entry : channels_) {
    messages_changed |= entry.second->ApplySenderProfile(
        *id, cached->display_name, cached->avatar_file_id);
  }
  if (!profile_changed && !messages_changed) {
    return;
  }
  if ((profile_changed || messages_changed) && store_) {
    store_->UpdateSenderProfile(*id, cached->display_name,
                                cached->avatar_file_id);
  }

  base::Value::Dict payload;
  payload.Set("user_id", *id);
  payload.Set("display_name", cached->display_name);
  payload.Set("avatar_file_id", cached->avatar_file_id);
  payload.Set("profile_updated_at",
              static_cast<double>(cached->profile_updated_at));
  dispatcher_->Dispatch("chat.sender.updated", WriteJson(payload));
}

void MessageChannelManager::OnUserProfilesLoaded(
    std::vector<UserProfile> profiles) {
  profile_cache_.SetProfiles(std::move(profiles));
}

void MessageChannelManager::SyncStickers() {
  if (!signaling_ || signaling_->state() != SignalingClient::State::kReady) {
    return;
  }
  signaling_->SendMessage("stickers.list", base::Value::Dict());
}

void MessageChannelManager::AddSticker(const std::string& file_id) {
  if (file_id.empty() || !signaling_ ||
      signaling_->state() != SignalingClient::State::kReady) {
    return;
  }
  base::Value::Dict data;
  data.Set("file_id", file_id);
  signaling_->SendMessage("stickers.add", std::move(data));
}

void MessageChannelManager::RemoveSticker(const std::string& file_id) {
  if (file_id.empty() || !signaling_ ||
      signaling_->state() != SignalingClient::State::kReady) {
    return;
  }
  base::Value::Dict data;
  data.Set("file_id", file_id);
  signaling_->SendMessage("stickers.remove", std::move(data));
}

void MessageChannelManager::ApplyStickers(const base::Value::List& list) {
  stickers_.clear();
  stickers_server_loaded_ = true;
  for (const base::Value& item : list) {
    const base::Value::Dict* dict = item.GetIfDict();
    if (!dict) {
      continue;
    }
    UserSticker sticker;
    if (const std::string* id = dict->FindString("id")) {
      sticker.id = *id;
    }
    if (const std::string* file_id = dict->FindString("file_id")) {
      sticker.file_id = *file_id;
    }
    if (const std::string* name = dict->FindString("name")) {
      sticker.name = *name;
    }
    if (const std::string* mime = dict->FindString("mime")) {
      sticker.mime = *mime;
    }
    if (std::optional<double> size = dict->FindDouble("size_bytes")) {
      sticker.size_bytes = static_cast<int64_t>(*size);
    }
    if (std::optional<double> created = dict->FindDouble("created_at")) {
      sticker.created_at = static_cast<int64_t>(*created);
    }
    if (!sticker.file_id.empty()) {
      stickers_.push_back(std::move(sticker));
    }
  }
  if (store_) {
    store_->ReplaceUserStickers(stickers_);
  }
  DispatchStickersUpdated();
}

void MessageChannelManager::OnStickersLoaded(
    std::vector<UserSticker> stickers) {
  if (stickers_server_loaded_) {
    return;
  }
  stickers_ = std::move(stickers);
  DispatchStickersUpdated();
}

void MessageChannelManager::DispatchStickersUpdated() {
  base::Value::List list;
  for (const UserSticker& sticker : stickers_) {
    base::Value::Dict item;
    item.Set("id", sticker.id);
    item.Set("file_id", sticker.file_id);
    item.Set("name", sticker.name);
    item.Set("mime", sticker.mime);
    item.Set("size_bytes", static_cast<double>(sticker.size_bytes));
    item.Set("created_at", static_cast<double>(sticker.created_at));
    list.Append(std::move(item));
  }
  base::Value::Dict payload;
  payload.Set("stickers", std::move(list));
  dispatcher_->Dispatch("stickers.updated", WriteJson(payload));
}

std::string MessageChannelManager::GetStickersJson() const {
  base::Value::List list;
  for (const UserSticker& sticker : stickers_) {
    base::Value::Dict item;
    item.Set("id", sticker.id);
    item.Set("file_id", sticker.file_id);
    item.Set("name", sticker.name);
    item.Set("mime", sticker.mime);
    item.Set("size_bytes", static_cast<double>(sticker.size_bytes));
    item.Set("created_at", static_cast<double>(sticker.created_at));
    list.Append(std::move(item));
  }
  base::Value::Dict payload;
  payload.Set("stickers", std::move(list));
  return WriteJson(payload);
}

void MessageChannelManager::OnRoomJoined(const Room& room) {
  if (!room_manager_) {
    return;
  }
  // 首次连接信任本地缓存；重连补一次离线期间的资料变更。
  if (joined_once_) {
    profile_cache_.BumpGeneration();
  } else {
    joined_once_ = true;
  }
  SyncStickers();
  // 重连后只补同步当前打开的频道；未打开频道的未读由 channels.list 提供。
  for (const Channel& channel : room_manager_->channels()) {
    if (channel.kind == ChannelKind::kText && channel.joined &&
        channel.id == active_channel_id_) {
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
  lru_channels_.remove(channel.id);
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
      lru_channels_.remove(channel.id);
    } else {
      TouchChannel(channel.id);
      return it->second.get();
    }
  }
  auto inserted = channels_.emplace(
      channel.id,
      std::make_unique<MessageChannel>(signaling_, session_, dispatcher_,
                                       store_, &profile_cache_, channel.id,
                                       channel.room_id, channel.domain_id));
  TouchChannel(channel.id);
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

void MessageChannelManager::HandleChannelActivity(
    const base::Value::Dict& data) {
  if (!room_manager_) {
    return;
  }
  const std::string* channel_id = data.FindString("channel_id");
  const std::string* sender_id = data.FindString("sender_id");
  std::optional<double> server_seq = data.FindDouble("server_seq");
  if (!channel_id || !sender_id || !server_seq) {
    return;
  }
  const std::string* message_id = data.FindString("id");
  if (!message_id) {
    message_id = data.FindString("client_msg_id");
  }
  const std::string* sender_name = data.FindString("sender_name");
  const std::string* kind = data.FindString("kind");
  const std::string* body = data.FindString("body");
  std::optional<double> created_at_ms = data.FindDouble("created_at_ms");

  std::string preview;
  if (kind && *kind == "image") {
    preview = "[图片]";
  } else if (kind && *kind == "video") {
    preview = "[视频]";
  } else if (kind && *kind == "file") {
    preview = "[文件]";
  } else if (kind && *kind == "sticker") {
    preview = "[表情]";
  } else {
    preview = body ? EmojiCatalog::Get().DisplayText(*body) : std::string();
  }

  const bool mine = session_ && session_->IsLoggedIn() &&
                    session_->user().id == *sender_id;
  const bool active = *channel_id == active_channel_id_;
  room_manager_->ApplyChannelActivity(
      *channel_id, message_id ? *message_id : std::string(), *sender_id,
      sender_name ? *sender_name : std::string(),
      kind ? *kind : "text", preview,
      created_at_ms ? static_cast<int64_t>(*created_at_ms) : 0,
      static_cast<int64_t>(*server_seq), !mine && !active);

  const Channel* channel = room_manager_->FindChannel(*channel_id);
  base::Value::Dict payload;
  payload.Set("channel_id", *channel_id);
  payload.Set("channel_name", channel ? channel->name : std::string());
  payload.Set("sender_id", *sender_id);
  payload.Set("sender_name",
              sender_name ? *sender_name : std::string());
  payload.Set("preview", preview);
  payload.Set("server_seq", static_cast<double>(*server_seq));
  payload.Set("created_at_ms",
              created_at_ms ? *created_at_ms : 0.0);
  payload.Set("unread_count", channel ? channel->unread_count : 0);
  payload.Set("should_notify", !mine && !active);
  dispatcher_->Dispatch("chat.channel.activity", WriteJson(payload));
}

void MessageChannelManager::SendChannelRead(const std::string& channel_id,
                                            int64_t last_read_seq) {
  if (!signaling_ || !room_manager_ || last_read_seq <= 0) {
    return;
  }
  const Channel* channel = room_manager_->FindChannel(channel_id);
  if (!channel || channel->kind != ChannelKind::kText ||
      last_read_seq <= channel->last_read_seq) {
    return;
  }
  auto it = reported_read_seq_.find(channel_id);
  if (it != reported_read_seq_.end() && last_read_seq <= it->second) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", channel->room_id);
  data.Set("channel_id", channel_id);
  data.Set("last_read_seq", static_cast<double>(last_read_seq));
  if (!signaling_->SendMessage("channel.read", std::move(data))) {
    return;
  }
  reported_read_seq_[channel_id] = last_read_seq;
}

void MessageChannelManager::MaybeSendReadForActiveChannel() {
  if (active_channel_id_.empty() || !room_manager_) {
    return;
  }
  const Channel* channel = room_manager_->FindChannel(active_channel_id_);
  MessageChannel* message_channel = GetChannel(active_channel_id_);
  if (!channel || !message_channel || channel->kind != ChannelKind::kText) {
    return;
  }
  if (channel->last_message_seq <= channel->last_read_seq ||
      message_channel->last_seq() < channel->last_message_seq) {
    return;
  }
  SendChannelRead(channel->id, channel->last_message_seq);
  room_manager_->ApplyChannelRead(channel->id, channel->last_message_seq);
}

void MessageChannelManager::TouchChannel(const std::string& channel_id) {
  if (channel_id.empty()) {
    return;
  }
  lru_channels_.remove(channel_id);
  lru_channels_.push_front(channel_id);
}

void MessageChannelManager::EvictChannelsIfNeeded() {
  while (channels_.size() > kMaxRetainedMessageChannels) {
    bool removed = false;
    for (auto it = lru_channels_.rbegin(); it != lru_channels_.rend(); ++it) {
      if (*it == active_channel_id_) {
        continue;
      }
      const auto channel = channels_.find(*it);
      if (channel == channels_.end()) {
        lru_channels_.erase(std::next(it).base());
        removed = true;
        break;
      }
      channels_.erase(channel);
      lru_channels_.erase(std::next(it).base());
      removed = true;
      break;
    }
    if (!removed) {
      break;
    }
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
