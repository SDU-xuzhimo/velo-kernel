// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_IDENTITY_USER_H_
#define VELO_CORE_SERVICES_IDENTITY_USER_H_

#include <string>

namespace velo {

// 服务端账号身份；id 由服务端生成，客户端不可覆盖。
struct User {
  User();
  User(const User&);
  User& operator=(const User&);
  ~User();

  std::string id;
  std::string username;
  std::string display_name;
  std::string avatar_file_id;
  bool password_change_required = false;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_IDENTITY_USER_H_
