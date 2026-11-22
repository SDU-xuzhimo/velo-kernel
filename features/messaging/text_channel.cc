// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/text_channel.h"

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

base::Value::Dict MessageToDict(const Message& message) {
  base::Value::Dict dict;
  dict.Set("id", message.id);
  dict.Set("room_id", message.room_id);
  dict.Set("sender_id", message.sender_id);
  dict.Set("sender_name", message.sender_name);
  dict.Set("body", message.body);
  dict.Set("created_at", static_cast<double>(message.created_at_ms));
  dict.Set("server_seq", static_cast<double>(message.server_seq));
  dict.Set("status", StatusToString(message.status));
  return dict;
}

}  // namespace

TextChannel::TextChannel(SignalingClient* signaling,
                         RoomManager* room_manager,
                         SessionProvider* session,
                         EventDispatcher* dispatcher)
    : signaling_(signaling),
      room_manager_(room_manager),
      session_(session),
      dispatcher_(dispatcher) {}

TextChannel::~TextChannel() = default;

void TextChannel::SendText(const std::string& body) {
  if (!signaling_ || !session_ || !session_->IsLoggedIn() ||
      room_id_.empty() || body.empty()) {
    return;
  }

  Message message;
  message.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  message.room_id = room_id_;
  message.sender_id = session_->user().id;
  message.sender_name = session_->user().display_name.empty()
                            ? session_->user().username
                            : session_->user().display_name;
  message.body = body;
  message.created_at_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  message.status = MessageStatus::kPending;
  messages_.push_back(message);
  EmitAdded(message);

  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("client_msg_id", message.id);
  data.Set("body", body);
  data.Set("created_at_ms", static_cast<double>(message.created_at_ms));
  if (!signaling_->SendMessage("msg.send", std::move(data))) {
    Message* stored = FindByClientId(message.id);
    if (stored) {
      stored->status = MessageStatus::kFailed;
      EmitUpdated(*stored);
    }
  }
}

void TextChannel::Clear() {
  messages_.clear();
  room_id_.clear();
  last_seq_ = 0;
  dispatcher_->Dispatch("chat.cleared", "{}");
}

void TextChannel::OnSignalingMessage(const std::string& type,
                                     const base::Value::Dict& data) {
  if (type == "msg.ack") {
    HandleAck(data);
  } else if (type == "msg.new") {
    HandleNew(data);
  } else if (type == "msg.history") {
    HandleHistory(data);
  } else if (type == "error") {
    HandleError(data);
  }
}

void TextChannel::OnRoomJoined(const Room& room) {
  if (room.id.empty()) {
    return;
  }
  const bool room_changed = room_id_ != room.id;
  if (room_changed && !messages_.empty()) {
    messages_.clear();
    last_seq_ = 0;
    dispatcher_->Dispatch("chat.cleared", "{}");
  }
  room_id_ = room.id;
  RequestHistory();
}

void TextChannel::OnRoomLeft() {
  Clear();
}

void TextChannel::RequestHistory() {
  if (!signaling_ || room_id_.empty()) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_id_);
  data.Set("after_seq", static_cast<double>(last_seq_));
  data.Set("limit", 50);
  signaling_->SendMessage("msg.history", std::move(data));
}

void TextChannel::HandleAck(const base::Value::Dict& data) {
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

void TextChannel::HandleNew(const base::Value::Dict& data) {
  Message incoming;
  if (!ParseMessage(data, &incoming)) {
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

void TextChannel::HandleHistory(const base::Value::Dict& data) {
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
    if (!ParseMessage(*dict, &message)) {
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
  payload.Set("room_id", room_id_);
  payload.Set("count", added);
  payload.Set("has_more", data.FindBool("has_more").value_or(false));
  dispatcher_->Dispatch("chat.history.loaded", WriteJson(payload));
}

void TextChannel::HandleError(const base::Value::Dict& data) {
  base::Value::Dict payload;
  const std::string* code = data.FindString("code");
  const std::string* message = data.FindString("message");
  payload.Set("code", code ? *code : "unknown");
  payload.Set("message", message ? *message : "Signaling error");
  dispatcher_->Dispatch("chat.error", WriteJson(payload));
}

bool TextChannel::ParseMessage(const base::Value::Dict& data,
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
  const std::string* room_id = data.FindString("room_id");

  message->id = id ? *id : std::string();
  message->room_id = room_id ? *room_id : room_id_;
  message->sender_id = *sender_id;
  message->sender_name = sender_name ? *sender_name : *sender_id;
  message->body = *body;
  message->server_seq = static_cast<int64_t>(*server_seq);
  message->status = MessageStatus::kSent;
  if (std::optional<double> created_at = data.FindDouble("created_at_ms")) {
    message->created_at_ms = static_cast<int64_t>(*created_at);
  }
  return true;
}

Message* TextChannel::FindByClientId(const std::string& client_id) {
  for (Message& message : messages_) {
    if (message.id == client_id) {
      return &message;
    }
  }
  return nullptr;
}

Message* TextChannel::FindByServerSeq(int64_t server_seq) {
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

void TextChannel::SortMessages() {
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

void TextChannel::EmitAdded(const Message& message) {
  base::Value::Dict payload;
  payload.Set("message", MessageToDict(message));
  dispatcher_->Dispatch("chat.message.added", WriteJson(payload));
}

void TextChannel::EmitUpdated(const Message& message) {
  base::Value::Dict payload;
  payload.Set("message", MessageToDict(message));
  dispatcher_->Dispatch("chat.message.updated", WriteJson(payload));
}

}  // namespace velo
