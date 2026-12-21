// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/room/channel.h"

#include <optional>
#include <utility>

namespace velo {

std::string ChannelKindToString(ChannelKind kind) {
  switch (kind) {
    case ChannelKind::kText:
      return "text";
    case ChannelKind::kVoice:
      return "voice";
  }
  return "text";
}

ChannelKind ChannelKindFromString(const std::string& value) {
  return value == "voice" ? ChannelKind::kVoice : ChannelKind::kText;
}

ChannelPermissions::ChannelPermissions() = default;
ChannelPermissions::ChannelPermissions(const ChannelPermissions&) = default;
ChannelPermissions& ChannelPermissions::operator=(const ChannelPermissions&) =
    default;
ChannelPermissions::~ChannelPermissions() = default;

Channel::Channel() = default;
Channel::Channel(const Channel& other) {
  *this = other;
}
Channel& Channel::operator=(const Channel& other) {
  if (this == &other) {
    return *this;
  }
  id = other.id;
  domain_id = other.domain_id;
  room_id = other.room_id;
  name = other.name;
  kind = other.kind;
  capacity = other.capacity;
  member_count = other.member_count;
  joined = other.joined;
  permissions = other.permissions;
  created_at_ms = other.created_at_ms;
  unread_count = other.unread_count;
  mention_count = other.mention_count;
  last_read_seq = other.last_read_seq;
  last_message_id = other.last_message_id;
  last_message_seq = other.last_message_seq;
  last_message_sender_id = other.last_message_sender_id;
  last_message_sender_name = other.last_message_sender_name;
  last_message_kind = other.last_message_kind;
  last_message_preview = other.last_message_preview;
  last_message_at_ms = other.last_message_at_ms;
  voice = other.voice.Clone();
  return *this;
}
Channel::~Channel() = default;

base::Value::Dict ChannelToValue(const Channel& channel) {
  base::Value::Dict value;
  value.Set("id", channel.id);
  value.Set("domain_id", channel.domain_id);
  value.Set("room_id", channel.room_id);
  value.Set("name", channel.name);
  value.Set("kind", ChannelKindToString(channel.kind));
  value.Set("capacity", channel.capacity);
  value.Set("member_count", channel.member_count);
  value.Set("joined", channel.joined);
  value.Set("created_at_ms", static_cast<double>(channel.created_at_ms));
  value.Set("unread_count", channel.unread_count);
  value.Set("mention_count", channel.mention_count);
  value.Set("last_read_seq", static_cast<double>(channel.last_read_seq));
  if (!channel.voice.empty()) {
    value.Set("voice", channel.voice.Clone());
  }
  if (channel.last_message_seq > 0 || !channel.last_message_preview.empty()) {
    base::Value::Dict last_message;
    last_message.Set("id", channel.last_message_id);
    last_message.Set("server_seq",
                     static_cast<double>(channel.last_message_seq));
    last_message.Set("sender_id", channel.last_message_sender_id);
    last_message.Set("sender_name", channel.last_message_sender_name);
    last_message.Set("kind", channel.last_message_kind);
    last_message.Set("preview", channel.last_message_preview);
    last_message.Set("created_at_ms",
                     static_cast<double>(channel.last_message_at_ms));
    value.Set("last_message", std::move(last_message));
  }

  base::Value::Dict permissions;
  permissions.Set("can_view", channel.permissions.can_view);
  permissions.Set("can_send_text", channel.permissions.can_send_text);
  permissions.Set("can_join_voice", channel.permissions.can_join_voice);
  permissions.Set("can_share_screen", channel.permissions.can_share_screen);
  permissions.Set("can_manage", channel.permissions.can_manage);
  value.Set("permissions", std::move(permissions));
  return value;
}

bool ChannelFromValue(const base::Value::Dict& value, Channel* channel) {
  const std::string* id = value.FindString("id");
  if (!id || !channel) {
    return false;
  }
  channel->id = *id;
  if (const std::string* domain_id = value.FindString("domain_id")) {
    channel->domain_id = *domain_id;
  }
  if (const std::string* room_id = value.FindString("room_id")) {
    channel->room_id = *room_id;
  }
  if (const std::string* name = value.FindString("name")) {
    channel->name = *name;
  }
  if (const std::string* kind = value.FindString("kind")) {
    channel->kind = ChannelKindFromString(*kind);
  }
  if (std::optional<int> capacity = value.FindInt("capacity")) {
    channel->capacity = *capacity;
  }
  if (std::optional<int> member_count = value.FindInt("member_count")) {
    channel->member_count = *member_count;
  }
  if (std::optional<bool> joined = value.FindBool("joined")) {
    channel->joined = *joined;
  }
  if (std::optional<double> created_at = value.FindDouble("created_at_ms")) {
    channel->created_at_ms = static_cast<int64_t>(*created_at);
  }
  if (std::optional<int> unread = value.FindInt("unread_count")) {
    channel->unread_count = *unread;
  }
  if (std::optional<int> mentions = value.FindInt("mention_count")) {
    channel->mention_count = *mentions;
  }
  if (std::optional<double> last_read = value.FindDouble("last_read_seq")) {
    channel->last_read_seq = static_cast<int64_t>(*last_read);
  }
  if (const base::Value::Dict* last_message =
          value.FindDict("last_message")) {
    if (const std::string* message_id = last_message->FindString("id")) {
      channel->last_message_id = *message_id;
    }
    if (std::optional<double> seq = last_message->FindDouble("server_seq")) {
      channel->last_message_seq = static_cast<int64_t>(*seq);
    }
    if (const std::string* sender_id =
            last_message->FindString("sender_id")) {
      channel->last_message_sender_id = *sender_id;
    }
    if (const std::string* sender_name =
            last_message->FindString("sender_name")) {
      channel->last_message_sender_name = *sender_name;
    }
    if (const std::string* kind = last_message->FindString("kind")) {
      channel->last_message_kind = *kind;
    }
    if (const std::string* preview = last_message->FindString("preview")) {
      channel->last_message_preview = *preview;
    }
    if (std::optional<double> at =
            last_message->FindDouble("created_at_ms")) {
      channel->last_message_at_ms = static_cast<int64_t>(*at);
    }
  }
  if (const base::Value::Dict* voice = value.FindDict("voice")) {
    channel->voice = voice->Clone();
  } else {
    channel->voice.clear();
  }
  if (const base::Value::Dict* permissions =
          value.FindDict("permissions")) {
    if (std::optional<bool> can_view = permissions->FindBool("can_view")) {
      channel->permissions.can_view = *can_view;
    }
    if (std::optional<bool> can_send_text =
            permissions->FindBool("can_send_text")) {
      channel->permissions.can_send_text = *can_send_text;
    }
    if (std::optional<bool> can_join_voice =
            permissions->FindBool("can_join_voice")) {
      channel->permissions.can_join_voice = *can_join_voice;
    }
    if (std::optional<bool> can_share_screen =
            permissions->FindBool("can_share_screen")) {
      channel->permissions.can_share_screen = *can_share_screen;
    }
    if (std::optional<bool> can_manage =
            permissions->FindBool("can_manage")) {
      channel->permissions.can_manage = *can_manage;
    }
  }
  return true;
}

}  // namespace velo
