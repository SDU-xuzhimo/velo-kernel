// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_SQLITE_MESSAGE_STORE_H_
#define VELO_FEATURES_MESSAGING_SQLITE_MESSAGE_STORE_H_

#include <memory>

#include "base/files/file_path.h"
#include "base/memory/ref_counted.h"
#include "base/task/sequenced_task_runner.h"
#include "velo/features/messaging/message_store.h"

namespace velo {

// SQLite 消息存储的异步门面。实际数据库读写全部在后台 SequencedTaskRunner
// 上执行，避免阻塞 UI 线程。
class SQLiteMessageStore : public MessageStore {
 public:
  explicit SQLiteMessageStore(base::FilePath db_path);
  SQLiteMessageStore(const SQLiteMessageStore&) = delete;
  SQLiteMessageStore& operator=(const SQLiteMessageStore&) = delete;
  ~SQLiteMessageStore() override;

  // MessageStore:
  void Initialize(BoolCallback callback) override;
  void LoadChannels(const std::string& room_id,
                    ChannelsCallback callback) override;
  void SaveChannels(const std::string& room_id,
                    std::vector<Channel> channels) override;
  void LoadMessages(const std::string& channel_id,
                    int limit,
                    MessagesCallback callback) override;
  void SetLastSeq(const std::string& channel_id, int64_t last_seq) override;
  void UpsertMessage(Message message) override;
  void DeleteMessage(const std::string& channel_id,
                     const std::string& message_id) override;
  void UpdateSenderProfile(const std::string& sender_id,
                           const std::string& display_name,
                           const std::string& avatar_file_id) override;
  void LoadUserProfiles(UserProfilesCallback callback) override;
  void UpsertUserProfile(UserProfile profile) override;
  void LoadUserStickers(UserStickersCallback callback) override;
  void ReplaceUserStickers(std::vector<UserSticker> stickers) override;
  void ClearAll() override;

 private:
  class Core;

  scoped_refptr<Core> core_;
  scoped_refptr<base::SequencedTaskRunner> task_runner_;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_SQLITE_MESSAGE_STORE_H_
