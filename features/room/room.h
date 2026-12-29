// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_ROOM_ROOM_H_
#define VELO_FEATURES_ROOM_ROOM_H_

#include <string>

#include "base/values.h"

namespace velo {

struct Room {
  Room();
  Room(const Room&);
  Room& operator=(const Room&);
  ~Room();

  std::string domain_id;
  std::string id;
  std::string name;
};

// 房间内当前在线的用户快照（由服务端 presence 广播下发）。
struct OnlineUser {
  OnlineUser();
  OnlineUser(const OnlineUser&);
  OnlineUser& operator=(const OnlineUser&);
  ~OnlineUser();

  std::string id;
  std::string username;
  std::string display_name;
  std::string avatar_file_id;
};

base::Value::Dict OnlineUserToValue(const OnlineUser& user);

}  // namespace velo

#endif  // VELO_FEATURES_ROOM_ROOM_H_
