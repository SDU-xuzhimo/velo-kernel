// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/message_channel.h"

#include "velo/features/messaging/message_store.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace velo {

namespace {

constexpr size_t kMaxMessageBodyBytes = 4096;

std::string StatusToString(MessageStatus status) {
  switch (status) {
    case MessageStatus::kPending:
      return "pending";
    case MessageStatus::kSent:
      return "sent";
    case MessageStatus::kFailed:
      return "failed";
  }
  return "pending";
}

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

base::Value::Dict AttachmentToDict(const Attachment& attachment) {
  base::Value::Dict dict;
  dict.Set("file_id", attachment.file_id);
  dict.Set("kind", MessageKindToString(attachment.kind));
  dict.Set("name", attachment.name);
  dict.Set("mime", attachment.mime);
  dict.Set("size", static_cast<double>(attachment.size_bytes));
  dict.Set("width", attachment.width);
  dict.Set("height", attachment.height);
  dict.Set("duration_ms", static_cast<double>(attachment.duration_ms));
  dict.Set("thumbnail_url", attachment.thumbnail_url);
  dict.Set("download_url", attachment.download_url);
  dict.Set("sha256", attachment.sha256);
  dict.Set("sticker", attachment.sticker);
  return dict;
}

bool ParseAttachment(const base::Value::Dict& dict, Attachment* attachment) {
  const std::string* file_id = dict.FindString("file_id");
  if (!file_id) {
    return false;
  }
  attachment->file_id = *file_id;
  if (const std::string* kind = dict.FindString("kind")) {
    attachment->kind = MessageKindFromString(*kind);
  }
  if (const std::string* name = dict.FindString("name")) {
    attachment->name = *name;
  }
  if (const std::string* mime = dict.FindString("mime")) {
    attachment->mime = *mime;
  }
  if (std::optional<double> size = dict.FindDouble("size")) {
    attachment->size_bytes = static_cast<int64_t>(*size);
  }
  if (std::optional<int> width = dict.FindInt("width")) {
    attachment->width = *width;
  }
  if (std::optional<int> height = dict.FindInt("height")) {
    attachment->height = *height;
  }
  if (std::optional<double> duration = dict.FindDouble("duration_ms")) {
    attachment->duration_ms = static_cast<int64_t>(*duration);
  }
  if (const std::string* url = dict.FindString("thumbnail_url")) {
    attachment->thumbnail_url = *url;
  }
  if (const std::string* url = dict.FindString("download_url")) {
    attachment->download_url = *url;
  }
  if (const std::string* sha256 = dict.FindString("sha256")) {
    attachment->sha256 = *sha256;
  }
  attachment->sticker = dict.FindBool("sticker").value_or(false);
  return true;
}

base::Value::Dict MessageToDict(const Message& message) {
  base::Value::Dict dict;
  dict.Set("id", message.id);
  dict.Set("domain_id", message.domain_id);
  dict.Set("room_id", message.room_id);
  dict.Set("channel_id", message.channel_id);
  dict.Set("sender_id", message.sender_id);
  dict.Set("sender_name", message.sender_name);
  dict.Set("sender_avatar_file_id", message.sender_avatar_file_id);
  dict.Set("body", message.body);
  dict.Set("kind", MessageKindToString(message.kind));
  base::Value::List attachments;
  for (const Attachment& attachment : message.attachments) {
    attachments.Append(AttachmentToDict(attachment));
  }
  dict.Set("attachments", std::move(attachments));
  dict.Set("created_at_ms", static_cast<double>(message.created_at_ms));
  dict.Set("server_seq", static_cast<double>(message.server_seq));
  dict.Set("status", StatusToString(message.status));
  return dict;
}

}  // namespace

MessageChannel::MessageChannel(SignalingClient* signaling,
                               SessionProvider* session,
                               EventDispatcher* dispatcher,
                               MessageStore* store,
                               UserProfileCache* profile_cache,
                               std::string channel_id,
                               std::string room_id,
                               std::string domain_id)
    : signaling_(signaling),
      session_(session),
      dispatcher_(dispatcher),
      store_(store),
      profile_cache_(profile_cache),
      channel_id_(std::move(channel_id)),
      room_id_(std::move(room_id)),
      domain_id_(std::move(domain_id)) {}

MessageChannel::~MessageChannel() = default;

void MessageChannel::Open() {
  if (opened_) {
    return;
  }
  opened_ = true;

  // 先读本地缓存：离线/冷启动也能立即显示历史，再向服务端补缺口。
  if (!store_) {
    FlushPending();
    RequestHistory();
    return;
  }
  store_->LoadMessages(
      channel_id_, /*limit=*/200,
      base::BindOnce(&MessageChannel::OnLocalMessagesLoaded,
                     weak_factory_.GetWeakPtr()));
}

void MessageChannel::OnLocalMessagesLoaded(std::vector<Message> local,
                                           int64_t last_seq) {
  if (!opened_) {
    return;
  }
  std::vector<Message> existing = std::move(messages_);
  messages_ = std::move(local);
  last_seq_ = std::max(last_seq_, last_seq);
  highest_seen_seq_ = std::max(highest_seen_seq_, last_seq_);
  std::set<std::string> existing_ids;
  std::set<int64_t> existing_seqs;
  for (const Message& stored : messages_) {
    if (!stored.id.empty()) {
      existing_ids.insert(stored.id);
    }
    if (stored.server_seq > 0) {
      existing_seqs.insert(stored.server_seq);
    }
  }
  for (Message& message : existing) {
    const bool duplicate =
        (!message.id.empty() && existing_ids.contains(message.id)) ||
        (message.server_seq > 0 && existing_seqs.contains(message.server_seq));
    if (duplicate) {
      continue;
    }
    if (!message.id.empty()) {
      existing_ids.insert(message.id);
    }
    if (message.server_seq > 0) {
      existing_seqs.insert(message.server_seq);
    }
    messages_.push_back(std::move(message));
  }
  SortMessages();
  UpdateOldestSeq();
  has_more_older_ = oldest_seq_ > 1;
  for (const Message& message : messages_) {
    EmitAdded(message);
  }
  if (!messages_.empty()) {
    EmitHistoryLoaded(static_cast<int>(messages_.size()), false);
  }
  RequestSenderProfiles();
  FlushPending();
  if (oldest_seq_ == 0) {
    // 本地没有任何服务端消息：默认只拉最新一页。
    RequestLatestHistory();
  } else {
    RequestHistory();
  }
}

void MessageChannel::ReplayMessages() {
  for (const Message& message : messages_) {
    EmitAdded(message);
  }
  if (!messages_.empty()) {
    EmitHistoryLoaded(static_cast<int>(messages_.size()), false);
  }
}

void MessageChannel::SyncFromLastSeq() {
  if (!opened_) {
    Open();
    return;
  }
  // 重连后旧连接上的历史请求不会再有响应，清掉 in-flight 标记。
  history_request_in_flight_ = false;
  profile_requests_in_flight_.clear();
  RequestSenderProfiles();
  FlushPending();
  if (oldest_seq_ == 0) {
    RequestLatestHistory();
  } else {
    RequestHistory();
  }
}

void MessageChannel::FlushPending() {
  if (!signaling_ || signaling_->state() != SignalingClient::State::kReady) {
    return;
  }
  for (Message& message : messages_) {
    if (message.status != MessageStatus::kPending) {
      continue;
    }
    // 服务端按 client_msg_id 幂等；重发安全，ACK 后再改为 sent。
    SendStoredMessage(message);
  }
}

bool MessageChannel::SendStoredMessage(const Message& message) {
  if (!signaling_ || signaling_->state() != SignalingClient::State::kReady) {
    return false;
  }
  base::Value::Dict data;
  data.Set("domain_id", message.domain_id);
  data.Set("room_id", message.room_id);
  data.Set("channel_id", message.channel_id);
  data.Set("client_msg_id", message.id);
  data.Set("body", message.body);
  data.Set("kind", MessageKindToString(message.kind));
  base::Value::List attachments;
  for (const Attachment& attachment : message.attachments) {
    attachments.Append(AttachmentToDict(attachment));
  }
  data.Set("attachments", std::move(attachments));
  data.Set("created_at_ms", static_cast<double>(message.created_at_ms));
  return signaling_->SendMessage("msg.send", std::move(data));
}

void MessageChannel::SendText(const std::string& body) {
  MessageDraft draft;
  draft.body = body;
  SendMessage(draft);
}

void MessageChannel::SendAttachment(const Attachment& attachment) {
  if (attachment.file_id.empty()) {
    return;
  }
  MessageDraft draft;
  draft.kind = attachment.kind;
  draft.attachments.push_back(attachment);
  SendMessage(draft);
}

void MessageChannel::SendMessage(const MessageDraft& draft) {
  if (!signaling_ || !session_ || !session_->IsLoggedIn() ||
      channel_id_.empty() || room_id_.empty() ||
      (draft.body.empty() && draft.attachments.empty())) {
    return;
  }
  if (draft.body.size() > kMaxMessageBodyBytes) {
    base::Value::Dict payload;
    payload.Set("code", "message_too_large");
    payload.Set("message", "Message is too large");
    payload.Set("channel_id", channel_id_);
    payload.Set("request_type", "msg.send");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
    return;
  }
  Message message;
  message.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  message.domain_id = domain_id_;
  message.room_id = room_id_;
  message.channel_id = channel_id_;
  message.sender_id = session_->user().id;
  message.sender_name = session_->user().display_name.empty()
                            ? session_->user().username
                            : session_->user().display_name;
  message.sender_avatar_file_id = session_->user().avatar_file_id;
  message.body = draft.body;
  message.kind = draft.kind;
  if (message.kind == MessageKind::kText && !draft.attachments.empty()) {
    message.kind = draft.attachments.front().kind;
  }
  message.attachments = draft.attachments;
  message.created_at_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  message.status = MessageStatus::kPending;
  messages_.push_back(message);
  if (!message.id.empty()) {
    message_index_by_id_[message.id] = messages_.size() - 1;
  }
  if (store_) {
    store_->UpsertMessage(message);
  }
  EmitAdded(message);
  // 离线或信令未就绪时保留 pending；重连后由 FlushPending 按序重发。
  SendStoredMessage(message);
}

void MessageChannel::Clear() {
  if (messages_.empty() && !opened_) {
    return;
  }
  messages_.clear();
  message_index_by_id_.clear();
  message_index_by_seq_.clear();
  last_seq_ = 0;
  oldest_seq_ = 0;
  highest_seen_seq_ = 0;
  history_request_in_flight_ = false;
  has_more_older_ = false;
  history_mode_ = HistoryRequestMode::kAfter;
  profile_requests_in_flight_.clear();
  opened_ = false;
  base::Value::Dict payload;
  payload.Set("channel_id", channel_id_);
  payload.Set("room_id", room_id_);
  dispatcher_->Dispatch("chat.cleared", WriteJson(payload));
}

void MessageChannel::OnSignalingMessage(const std::string& type,
                                        const base::Value::Dict& data) {
  const std::string* channel_id = data.FindString("channel_id");
  if (channel_id && *channel_id != channel_id_) {
    return;
  }
  if (type == "msg.ack") {
    HandleAck(data);
  } else if (type == "msg.new") {
    HandleNew(data);
  } else if (type == "msg.history") {
    HandleHistory(data);
  } else if (type == "msg.deleted") {
    HandleDeleted(data);
  }
}

bool MessageChannel::ApplySenderProfile(const std::string& sender_id,
                                        const std::string& display_name,
                                        const std::string& avatar_file_id) {
  if (sender_id.empty()) {
    return false;
  }
  bool changed = false;
  for (Message& message : messages_) {
    if (message.sender_id != sender_id) {
      continue;
    }
    if (message.sender_name != display_name) {
      message.sender_name = display_name;
      changed = true;
    }
    if (message.sender_avatar_file_id != avatar_file_id) {
      message.sender_avatar_file_id = avatar_file_id;
      changed = true;
    }
  }
  return changed;
}

void MessageChannel::TrimMessages(size_t max_messages) {
  if (messages_.size() <= max_messages) {
    return;
  }
  std::vector<Message> kept;
  kept.reserve(std::min(messages_.size(), max_messages + 8));
  size_t server_messages = 0;
  for (auto it = messages_.rbegin(); it != messages_.rend(); ++it) {
    if (it->server_seq <= 0) {
      // pending 消息必须保留，重连后还要重发。
      kept.push_back(std::move(*it));
      continue;
    }
    if (server_messages < max_messages) {
      kept.push_back(std::move(*it));
      ++server_messages;
    }
  }
  std::reverse(kept.begin(), kept.end());
  messages_ = std::move(kept);
  SortMessages();
  UpdateOldestSeq();
  has_more_older_ = true;
}

void MessageChannel::DeleteMessage(const std::string& message_id) {
  if (message_id.empty()) {
    return;
  }
  Message* message = FindByClientId(message_id);
  if (!message) {
    return;
  }
  if (message->server_seq == 0) {
    RemoveMessage(message_id);
    return;
  }
  if (!signaling_ || signaling_->state() != SignalingClient::State::kReady) {
    base::Value::Dict payload;
    payload.Set("code", "delete_offline");
    payload.Set("message", "Cannot delete a sent message while offline");
    payload.Set("channel_id", channel_id_);
    payload.Set("request_type", "msg.delete");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("channel_id", channel_id_);
  data.Set("client_msg_id", message_id);
  if (!signaling_->SendMessage("msg.delete", std::move(data))) {
    base::Value::Dict payload;
    payload.Set("code", "delete_failed");
    payload.Set("message", "Failed to send delete request");
    payload.Set("channel_id", channel_id_);
    payload.Set("request_type", "msg.delete");
    dispatcher_->Dispatch("chat.error", WriteJson(payload));
  }
}

void MessageChannel::RequestHistory() {
  if (!signaling_ || channel_id_.empty() || room_id_.empty() ||
      history_request_in_flight_) {
    return;
  }
  history_mode_ = HistoryRequestMode::kAfter;
  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("channel_id", channel_id_);
  data.Set("after_seq", static_cast<double>(last_seq_));
  data.Set("limit", 50);
  history_request_in_flight_ = true;
  if (!signaling_->SendMessage("msg.history", std::move(data))) {
    history_request_in_flight_ = false;
  }
}

void MessageChannel::RequestLatestHistory() {
  if (!signaling_ || channel_id_.empty() || room_id_.empty() ||
      history_request_in_flight_) {
    return;
  }
  history_mode_ = HistoryRequestMode::kLatest;
  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("channel_id", channel_id_);
  data.Set("latest", true);
  data.Set("limit", 50);
  history_request_in_flight_ = true;
  if (!signaling_->SendMessage("msg.history", std::move(data))) {
    history_request_in_flight_ = false;
  }
}

void MessageChannel::RequestOlderHistory() {
  if (!signaling_ || channel_id_.empty() || room_id_.empty() ||
      history_request_in_flight_ || !has_more_older_ || oldest_seq_ <= 1) {
    return;
  }
  history_mode_ = HistoryRequestMode::kBefore;
  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("channel_id", channel_id_);
  data.Set("before_seq", static_cast<double>(oldest_seq_));
  data.Set("limit", 50);
  history_request_in_flight_ = true;
  if (!signaling_->SendMessage("msg.history", std::move(data))) {
    history_request_in_flight_ = false;
  }
}

void MessageChannel::LoadOlderHistory() {
  RequestOlderHistory();
}

void MessageChannel::UpdateOldestSeq() {
  int64_t oldest = 0;
  for (const Message& message : messages_) {
    if (message.server_seq <= 0) {
      continue;
    }
    if (oldest == 0 || message.server_seq < oldest) {
      oldest = message.server_seq;
    }
  }
  oldest_seq_ = oldest;
}

void MessageChannel::AdvanceLoadedSeq() {
  const int64_t previous = last_seq_;
  while (FindByServerSeq(last_seq_ + 1)) {
    ++last_seq_;
  }
  if (last_seq_ != previous && store_) {
    store_->SetLastSeq(channel_id_, last_seq_);
  }
  highest_seen_seq_ = std::max(highest_seen_seq_, last_seq_);
}

void MessageChannel::MaybeRequestGapFill() {
  if (history_request_in_flight_) {
    return;
  }
  if (highest_seen_seq_ > last_seq_) {
    RequestHistory();
  }
}

void MessageChannel::RequestSenderProfiles() {
  if (!signaling_ || messages_.empty()) {
    return;
  }
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  std::set<std::string> seen;
  std::vector<std::string> user_ids;
  for (const Message& message : messages_) {
    if (message.sender_id.empty() || !seen.insert(message.sender_id).second) {
      continue;
    }
    if (profile_requests_in_flight_.contains(message.sender_id)) {
      continue;
    }
    if (profile_cache_ &&
        !profile_cache_->NeedsRefresh(message.sender_id, now_ms)) {
      continue;
    }
    user_ids.push_back(message.sender_id);
  }
  for (size_t offset = 0; offset < user_ids.size(); offset += 200) {
    base::Value::List batch;
    const size_t end = std::min(offset + 200, user_ids.size());
    for (size_t i = offset; i < end; ++i) {
      batch.Append(user_ids[i]);
      profile_requests_in_flight_.insert(user_ids[i]);
    }
    base::Value::Dict data;
    data.Set("user_ids", std::move(batch));
    if (!signaling_->SendMessage("users.profiles", std::move(data))) {
      for (size_t i = offset; i < end; ++i) {
        profile_requests_in_flight_.erase(user_ids[i]);
      }
    }
  }
}

void MessageChannel::MaybeRequestSenderProfile(const std::string& sender_id) {
  if (sender_id.empty() || !signaling_ ||
      profile_requests_in_flight_.contains(sender_id)) {
    return;
  }
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  if (profile_cache_ && !profile_cache_->NeedsRefresh(sender_id, now_ms)) {
    return;
  }
  base::Value::List batch;
  batch.Append(sender_id);
  profile_requests_in_flight_.insert(sender_id);
  base::Value::Dict data;
  data.Set("user_ids", std::move(batch));
  if (!signaling_->SendMessage("users.profiles", std::move(data))) {
    profile_requests_in_flight_.erase(sender_id);
  }
}

void MessageChannel::OnSenderProfilesReceived(
    const std::vector<std::string>& user_ids) {
  for (const std::string& user_id : user_ids) {
    profile_requests_in_flight_.erase(user_id);
  }
}

void MessageChannel::ClearProfileRequests() {
  profile_requests_in_flight_.clear();
}

void MessageChannel::HandleAck(const base::Value::Dict& data) {
  const std::string* client_id = data.FindString("client_msg_id");
  std::optional<double> server_seq = data.FindDouble("server_seq");
  if (!client_id || !server_seq) {
    return;
  }
  Message* message = FindByClientId(*client_id);
  if (!message) {
    return;
  }
  message->server_seq = static_cast<int64_t>(*server_seq);
  message->status = MessageStatus::kSent;
  highest_seen_seq_ = std::max(highest_seen_seq_, message->server_seq);
  if (message->server_seq == last_seq_ + 1) {
    last_seq_ = message->server_seq;
    if (store_) {
      store_->SetLastSeq(channel_id_, last_seq_);
    }
  }
  if (store_) {
    store_->UpsertMessage(*message);
  }
  EmitUpdated(*message);
  SortMessages();
  AdvanceLoadedSeq();
  MaybeRequestGapFill();
}

void MessageChannel::HandleNew(const base::Value::Dict& data) {
  Message incoming;
  if (!ParseMessage(data, &incoming) || incoming.channel_id != channel_id_) {
    return;
  }

  highest_seen_seq_ = std::max(highest_seen_seq_, incoming.server_seq);
  Message* existing = FindByServerSeq(incoming.server_seq);
  if (!existing && !incoming.id.empty()) {
    existing = FindByClientId(incoming.id);
  }
  if (existing) {
    existing->server_seq = incoming.server_seq;
    existing->sender_id = incoming.sender_id;
    existing->sender_name = incoming.sender_name;
    existing->sender_avatar_file_id = incoming.sender_avatar_file_id;
    existing->body = incoming.body;
    existing->kind = incoming.kind;
    existing->attachments = incoming.attachments;
    if (incoming.created_at_ms > 0) {
      existing->created_at_ms = incoming.created_at_ms;
    }
    existing->status = MessageStatus::kSent;
    if (store_) {
      store_->UpsertMessage(*existing);
    }
  } else {
    messages_.push_back(incoming);
    if (store_) {
      store_->UpsertMessage(incoming);
    }
  }
  if (incoming.server_seq == last_seq_ + 1) {
    last_seq_ = incoming.server_seq;
    if (store_) {
      store_->SetLastSeq(channel_id_, last_seq_);
    }
  }
  if (existing) {
    EmitUpdated(*existing);
  } else {
    EmitAdded(incoming);
  }
  if (!incoming.sender_id.empty()) {
    MaybeRequestSenderProfile(incoming.sender_id);
  }
  SortMessages();
  AdvanceLoadedSeq();
  MaybeRequestGapFill();
}

void MessageChannel::HandleDeleted(const base::Value::Dict& data) {
  const std::string* client_id = data.FindString("client_msg_id");
  if (!client_id) {
    client_id = data.FindString("message_id");
  }
  if (client_id) {
    RemoveMessage(*client_id);
  }
}

void MessageChannel::RemoveMessage(const std::string& message_id) {
  for (auto it = messages_.begin(); it != messages_.end(); ++it) {
    if (it->id == message_id) {
      messages_.erase(it);
      RebuildIndexes();
      UpdateOldestSeq();
      if (store_) {
        store_->DeleteMessage(channel_id_, message_id);
      }
      EmitDeleted(message_id);
      return;
    }
  }
}

void MessageChannel::HandleHistory(const base::Value::Dict& data) {
  history_request_in_flight_ = false;
  const HistoryRequestMode mode = history_mode_;
  const base::Value::List* list = data.FindList("messages");
  if (!list) {
    MaybeRequestGapFill();
    return;
  }
  const int64_t before = last_seq_;
  int64_t page_max_seq = 0;
  int added = 0;
  for (const base::Value& item : *list) {
    const base::Value::Dict* dict = item.GetIfDict();
    if (!dict) {
      continue;
    }
    Message message;
    if (!ParseMessage(*dict, &message) || message.channel_id != channel_id_) {
      continue;
    }
    page_max_seq = std::max(page_max_seq, message.server_seq);
    highest_seen_seq_ = std::max(highest_seen_seq_, message.server_seq);
    Message* existing = FindByServerSeq(message.server_seq);
    if (!existing && !message.id.empty()) {
      existing = FindByClientId(message.id);
    }
    if (existing) {
      *existing = std::move(message);
      if (store_) {
        store_->UpsertMessage(*existing);
      }
      EmitUpdated(*existing);
      continue;
    }
    messages_.push_back(message);
    if (store_) {
      store_->UpsertMessage(message);
    }
    EmitAdded(message);
    ++added;
  }
  if (mode != HistoryRequestMode::kBefore && page_max_seq > last_seq_) {
    // 服务端可能删过消息，seq 不连续；以本页最大 seq 作为新的历史游标，
    // 避免被一个已删除的 seq 永久卡住。
    last_seq_ = page_max_seq;
    if (store_) {
      store_->SetLastSeq(channel_id_, last_seq_);
    }
  }
  SortMessages();
  UpdateOldestSeq();
  AdvanceLoadedSeq();

  const bool has_more = data.FindBool("has_more").value_or(false);
  if (mode == HistoryRequestMode::kLatest) {
    has_more_older_ = has_more || oldest_seq_ > 1;
  } else if (mode == HistoryRequestMode::kBefore) {
    has_more_older_ = has_more;
  }
  EmitHistoryLoaded(added, has_more);
  if (added > 0) {
    RequestSenderProfiles();
  }

  if (mode == HistoryRequestMode::kAfter) {
    // 自动翻页，直到没有更多新历史，或者实时消息留下的缺口也被补上。
    // 如果这一页没有推进 last_seq_，就停止，避免服务端异常时死循环。
    if ((has_more || highest_seen_seq_ > last_seq_) && last_seq_ > before) {
      RequestHistory();
    }
  } else if (mode == HistoryRequestMode::kLatest) {
    // 拉最新页期间如果有实时消息跳到了页尾之后，继续补新消息缺口。
    MaybeRequestGapFill();
  }
}

bool MessageChannel::ParseMessage(const base::Value::Dict& data,
                                  Message* message) const {
  const std::string* body = data.FindString("body");
  const std::string* sender_id = data.FindString("sender_id");
  std::optional<double> server_seq = data.FindDouble("server_seq");
  if (!body || !sender_id || !server_seq) {
    return false;
  }

  const std::string* id = data.FindString("client_msg_id");
  if (!id) {
    id = data.FindString("id");
  }
  const std::string* sender_name = data.FindString("sender_name");
  const std::string* sender_avatar_file_id =
      data.FindString("sender_avatar_file_id");
  const std::string* domain_id = data.FindString("domain_id");
  const std::string* room_id = data.FindString("room_id");
  const std::string* channel_id = data.FindString("channel_id");

  message->id = id ? *id : std::string();
  message->domain_id = domain_id ? *domain_id : domain_id_;
  message->room_id = room_id ? *room_id : room_id_;
  message->channel_id = channel_id ? *channel_id : channel_id_;
  message->sender_id = *sender_id;
  message->sender_name = sender_name ? *sender_name : *sender_id;
  message->sender_avatar_file_id =
      sender_avatar_file_id ? *sender_avatar_file_id : std::string();
  message->body = *body;
  if (const std::string* kind = data.FindString("kind")) {
    message->kind = MessageKindFromString(*kind);
  }
  if (const base::Value::List* attachments = data.FindList("attachments")) {
    for (const base::Value& item : *attachments) {
      const base::Value::Dict* dict = item.GetIfDict();
      Attachment attachment;
      if (dict && ParseAttachment(*dict, &attachment)) {
        message->attachments.push_back(std::move(attachment));
      }
    }
  }
  message->server_seq = static_cast<int64_t>(*server_seq);
  message->status = MessageStatus::kSent;
  if (std::optional<double> created_at = data.FindDouble("created_at_ms")) {
    message->created_at_ms = static_cast<int64_t>(*created_at);
  }
  return true;
}

Message* MessageChannel::FindByClientId(const std::string& client_id) {
  auto it = message_index_by_id_.find(client_id);
  if (it == message_index_by_id_.end() || it->second >= messages_.size()) {
    return nullptr;
  }
  return &messages_[it->second];
}

Message* MessageChannel::FindByServerSeq(int64_t server_seq) {
  if (server_seq <= 0) {
    return nullptr;
  }
  auto it = message_index_by_seq_.find(server_seq);
  if (it == message_index_by_seq_.end() || it->second >= messages_.size()) {
    return nullptr;
  }
  return &messages_[it->second];
}

void MessageChannel::SortMessages() {
  std::stable_sort(messages_.begin(), messages_.end(),
                   [](const Message& a, const Message& b) {
                     const bool a_acked = a.server_seq > 0;
                     const bool b_acked = b.server_seq > 0;
                     if (a_acked != b_acked) {
                       return a_acked;
                     }
                     if (a_acked) {
                       return a.server_seq < b.server_seq;
                     }
                     return a.created_at_ms < b.created_at_ms;
                   });
  RebuildIndexes();
}

void MessageChannel::RebuildIndexes() {
  message_index_by_id_.clear();
  message_index_by_seq_.clear();
  message_index_by_id_.reserve(messages_.size());
  message_index_by_seq_.reserve(messages_.size());
  for (size_t i = 0; i < messages_.size(); ++i) {
    if (!messages_[i].id.empty()) {
      message_index_by_id_[messages_[i].id] = i;
    }
    if (messages_[i].server_seq > 0) {
      message_index_by_seq_[messages_[i].server_seq] = i;
    }
  }
}

void MessageChannel::EmitAdded(const Message& message) {
  base::Value::Dict payload;
  payload.Set("message", MessageToDict(message));
  dispatcher_->Dispatch("chat.message.added", WriteJson(payload));
}

void MessageChannel::EmitUpdated(const Message& message) {
  base::Value::Dict payload;
  payload.Set("message", MessageToDict(message));
  dispatcher_->Dispatch("chat.message.updated", WriteJson(payload));
}

void MessageChannel::EmitDeleted(const std::string& message_id) {
  base::Value::Dict payload;
  payload.Set("channel_id", channel_id_);
  payload.Set("message_id", message_id);
  dispatcher_->Dispatch("chat.message.deleted", WriteJson(payload));
}

void MessageChannel::EmitHistoryLoaded(int count, bool has_more) {
  base::Value::Dict payload;
  payload.Set("channel_id", channel_id_);
  payload.Set("room_id", room_id_);
  payload.Set("count", count);
  payload.Set("has_more", has_more);
  payload.Set("has_older", has_more_older_);
  dispatcher_->Dispatch("chat.history.loaded", WriteJson(payload));
}

}  // namespace velo
