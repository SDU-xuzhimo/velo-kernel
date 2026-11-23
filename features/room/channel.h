// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_ROOM_CHANNEL_H_
#define VELO_FEATURES_ROOM_CHANNEL_H_

#include <cstdint>
#include <string>

#include "base/values.h"

namespace velo {

enum class ChannelKind {
  kText,
  kVoice,
};

std::string ChannelKindToString(ChannelKind kind);
ChannelKind ChannelKindFromString(const std::string& value);

struct ChannelPermissions {
  ChannelPermissions();
  ChannelPermissions(const ChannelPermissions&);
  ChannelPermissions& operator=(const ChannelPermissions&);
  ~ChannelPermissions();

  bool can_view = true;
  bool can_send_text = false;
  bool can_join_voice = false;
  bool can_share_screen = false;
  bool can_manage = false;
};

// 频道是房间内的文本/语音单元；权限与成员数由服务端下发。
struct Channel {
  Channel();
  Channel(const Channel&);
  Channel& operator=(const Channel&);
  ~Channel();

  std::string id;
  std::string domain_id;
  std::string room_id;
  std::string name;
  ChannelKind kind = ChannelKind::kText;
  int capacity = 20;
  int member_count = 0;
  bool joined = false;
  ChannelPermissions permissions;
  int64_t created_at_ms = 0;
};

base::Value::Dict ChannelToValue(const Channel& channel);
bool ChannelFromValue(const base::Value::Dict& value, Channel* channel);

}  // namespace velo

#endif  // VELO_FEATURES_ROOM_CHANNEL_H_
