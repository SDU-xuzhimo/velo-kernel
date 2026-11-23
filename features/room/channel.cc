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
Channel::Channel(const Channel&) = default;
Channel& Channel::operator=(const Channel&) = default;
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
