// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_ROOM_ROOM_H_
#define VELO_FEATURES_ROOM_ROOM_H_

#include <string>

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

}  // namespace velo

#endif  // VELO_FEATURES_ROOM_ROOM_H_
