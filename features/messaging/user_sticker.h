// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_USER_STICKER_H_
#define VELO_FEATURES_MESSAGING_USER_STICKER_H_

#include <cstdint>
#include <string>

namespace velo {

// 账号级收藏表情。图片本身由文件下载缓存管理，这里只保存元数据。
struct UserSticker {
  UserSticker();
  UserSticker(const UserSticker&);
  UserSticker& operator=(const UserSticker&);
  ~UserSticker();

  std::string id;
  std::string file_id;
  std::string name;
  std::string mime;
  int64_t size_bytes = 0;
  int64_t created_at = 0;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_USER_STICKER_H_
