// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_MESSAGE_STORE_H_
#define VELO_FEATURES_MESSAGING_MESSAGE_STORE_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "velo/features/messaging/message.h"
#include "velo/features/messaging/user_profile.h"
#include "velo/features/messaging/user_sticker.h"
#include "velo/features/room/channel.h"

namespace velo {

// 客户端本地消息存储。所有读写异步执行，回调回到调用方 Sequence。
class MessageStore {
 public:
  using BoolCallback = base::OnceCallback<void(bool)>;
  using ChannelsCallback = base::OnceCallback<void(std::vector<Channel>)>;
  using MessagesCallback =
      base::OnceCallback<void(std::vector<Message>, int64_t last_seq)>;
  using UserProfilesCallback =
      base::OnceCallback<void(std::vector<UserProfile>)>;
  using UserStickersCallback =
      base::OnceCallback<void(std::vector<UserSticker>)>;

  virtual ~MessageStore() = default;

  virtual void Initialize(BoolCallback callback) = 0;

  virtual void LoadChannels(const std::string& room_id,
                            ChannelsCallback callback) = 0;
  virtual void SaveChannels(const std::string& room_id,
                            std::vector<Channel> channels) = 0;

  virtual void LoadMessages(const std::string& channel_id,
                            int limit,
                            MessagesCallback callback) = 0;
  virtual void SetLastSeq(const std::string& channel_id, int64_t last_seq) = 0;
  virtual void UpsertMessage(Message message) = 0;
  virtual void DeleteMessage(const std::string& channel_id,
                             const std::string& message_id) = 0;

  // 资料更新后批量刷新本地缓存里的发送者快照。
  virtual void UpdateSenderProfile(const std::string& sender_id,
                                   const std::string& display_name,
                                   const std::string& avatar_file_id) = 0;

  // 用户资料缓存持久化；key 是 user_id。
  virtual void LoadUserProfiles(UserProfilesCallback callback) = 0;
  virtual void UpsertUserProfile(UserProfile profile) = 0;

  // 收藏表情本地缓存；服务端仍为最终数据源。
  virtual void LoadUserStickers(UserStickersCallback callback) = 0;
  virtual void ReplaceUserStickers(std::vector<UserSticker> stickers) = 0;

  // 退出登录时清除本地消息，避免账号切换后读到上一个账号的数据。
  virtual void ClearAll() = 0;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_MESSAGE_STORE_H_
