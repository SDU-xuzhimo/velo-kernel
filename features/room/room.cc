// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/room/room.h"

#include <utility>

namespace velo {

Room::Room() = default;
Room::Room(const Room&) = default;
Room& Room::operator=(const Room&) = default;
Room::~Room() = default;

OnlineUser::OnlineUser() = default;
OnlineUser::OnlineUser(const OnlineUser&) = default;
OnlineUser& OnlineUser::operator=(const OnlineUser&) = default;
OnlineUser::~OnlineUser() = default;

base::Value::Dict OnlineUserToValue(const OnlineUser& user) {
  base::Value::Dict value;
  value.Set("id", user.id);
  value.Set("username", user.username);
  value.Set("display_name", user.display_name);
  value.Set("avatar_file_id", user.avatar_file_id);
  return value;
}

}  // namespace velo
