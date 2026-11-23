// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/message_channel.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/json/json_writer.h"
#include "base/time/time.h"
#include "base/uuid.h"

namespace velo {

namespace {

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
                               std::string channel_id,
                               std::string room_id,
                               std::string domain_id)
    : signaling_(signaling),
      session_(session),
      dispatcher_(dispatcher),
      channel_id_(std::move(channel_id)),
      room_id_(std::move(room_id)),
      domain_id_(std::move(domain_id)) {}

MessageChannel::~MessageChannel() = default;

void MessageChannel::Open() {
  if (opened_) {
    return;
  }
  opened_ = true;
  RequestHistory();
}

void MessageChannel::SendText(const std::string& body) {
  MessageDraft draft;
  draft.body = body;
  SendMessage(draft);
}

void MessageChannel::SendMessage(const MessageDraft& draft) {
  if (!signaling_ || !session_ || !session_->IsLoggedIn() ||
      channel_id_.empty() || room_id_.empty() ||
      (draft.body.empty() && draft.attachments.empty())) {
    return;
  }
  if (!draft.attachments.empty()) {
    // 附件上传尚未接入；避免发送不完整的附件消息。
    base::Value::Dict payload;
    payload.Set("code", "attachments_not_supported");
    payload.Set("message", "Attachment upload is not implemented yet");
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
  message.body = draft.body;
  message.kind = draft.kind;
  message.attachments = draft.attachments;
  message.created_at_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  message.status = MessageStatus::kPending;
  messages_.push_back(message);
  EmitAdded(message);

  base::Value::Dict data;
  data.Set("domain_id", domain_id_);
  data.Set("room_id", room_id_);
  data.Set("channel_id", channel_id_);
  data.Set("client_msg_id", message.id);
  data.Set("body", draft.body);
  data.Set("kind", MessageKindToString(message.kind));
  base::Value::List attachments;
  for (const Attachment& attachment : message.attachments) {
    attachments.Append(AttachmentToDict(attachment));
  }
  data.Set("attachments", std::move(attachments));
  data.Set("created_at_ms", static_cast<double>(message.created_at_ms));
  if (!signaling_->SendMessage("msg.send", std::move(data))) {
    Message* stored = FindByClientId(message.id);
    if (stored) {
      stored->status = MessageStatus::kFailed;
      EmitUpdated(*stored);
    }
  }
}

void MessageChannel::Clear() {
  if (messages_.empty() && !opened_) {
    return;
  }
  messages_.clear();
  last_seq_ = 0;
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
  }
}

void MessageChannel::RequestHistory() {
  if (!signaling_ || channel_id_.empty() || room_id_.empty()) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("channel_id", channel_id_);
  data.Set("after_seq", static_cast<double>(last_seq_));
  data.Set("limit", 50);
  signaling_->SendMessage("msg.history", std::move(data));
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
  last_seq_ = std::max(last_seq_, message->server_seq);
  EmitUpdated(*message);
  SortMessages();
}

void MessageChannel::HandleNew(const base::Value::Dict& data) {
  Message incoming;
  if (!ParseMessage(data, &incoming) || incoming.channel_id != channel_id_) {
    return;
  }

  Message* existing = FindByServerSeq(incoming.server_seq);
  if (!existing && !incoming.id.empty()) {
    existing = FindByClientId(incoming.id);
  }
  if (existing) {
    existing->server_seq = incoming.server_seq;
    existing->sender_id = incoming.sender_id;
    existing->sender_name = incoming.sender_name;
    existing->body = incoming.body;
    existing->kind = incoming.kind;
    existing->attachments = incoming.attachments;
    if (incoming.created_at_ms > 0) {
      existing->created_at_ms = incoming.created_at_ms;
    }
    existing->status = MessageStatus::kSent;
    last_seq_ = std::max(last_seq_, existing->server_seq);
    EmitUpdated(*existing);
  } else {
    messages_.push_back(incoming);
    last_seq_ = std::max(last_seq_, incoming.server_seq);
    EmitAdded(incoming);
  }
  SortMessages();
}

void MessageChannel::HandleHistory(const base::Value::Dict& data) {
  const base::Value::List* list = data.FindList("messages");
  if (!list) {
    return;
  }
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
    if (FindByServerSeq(message.server_seq) ||
        (!message.id.empty() && FindByClientId(message.id))) {
      continue;
    }
    messages_.push_back(message);
    last_seq_ = std::max(last_seq_, message.server_seq);
    EmitAdded(message);
    ++added;
  }
  SortMessages();

  base::Value::Dict payload;
  payload.Set("channel_id", channel_id_);
  payload.Set("room_id", room_id_);
  payload.Set("count", added);
  payload.Set("has_more", data.FindBool("has_more").value_or(false));
  dispatcher_->Dispatch("chat.history.loaded", WriteJson(payload));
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
  const std::string* domain_id = data.FindString("domain_id");
  const std::string* room_id = data.FindString("room_id");
  const std::string* channel_id = data.FindString("channel_id");

  message->id = id ? *id : std::string();
  message->domain_id = domain_id ? *domain_id : domain_id_;
  message->room_id = room_id ? *room_id : room_id_;
  message->channel_id = channel_id ? *channel_id : channel_id_;
  message->sender_id = *sender_id;
  message->sender_name = sender_name ? *sender_name : *sender_id;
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
  for (Message& message : messages_) {
    if (message.id == client_id) {
      return &message;
    }
  }
  return nullptr;
}

Message* MessageChannel::FindByServerSeq(int64_t server_seq) {
  if (server_seq <= 0) {
    return nullptr;
  }
  for (Message& message : messages_) {
    if (message.server_seq == server_seq) {
      return &message;
    }
  }
  return nullptr;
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

}  // namespace velo
