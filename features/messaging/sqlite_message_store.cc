// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/sqlite_message_store.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "sql/database.h"
#include "sql/meta_table.h"
#include "sql/statement.h"
#include "sql/transaction.h"

namespace velo {

namespace {

constexpr char kChannelsSchema[] = R"(
CREATE TABLE IF NOT EXISTS channels (
  id TEXT PRIMARY KEY,
  domain_id TEXT NOT NULL DEFAULT '',
  room_id TEXT NOT NULL,
  name TEXT NOT NULL,
  kind TEXT NOT NULL,
  capacity INTEGER NOT NULL DEFAULT 20,
  member_count INTEGER NOT NULL DEFAULT 0,
  joined INTEGER NOT NULL DEFAULT 0,
  can_send_text INTEGER NOT NULL DEFAULT 0,
  can_join_voice INTEGER NOT NULL DEFAULT 0,
  can_share_screen INTEGER NOT NULL DEFAULT 0,
  can_manage INTEGER NOT NULL DEFAULT 0,
  created_at_ms INTEGER NOT NULL DEFAULT 0,
  last_seq INTEGER NOT NULL DEFAULT 0,
  unread_count INTEGER NOT NULL DEFAULT 0,
  mention_count INTEGER NOT NULL DEFAULT 0,
  last_read_seq INTEGER NOT NULL DEFAULT 0,
  last_message_preview TEXT NOT NULL DEFAULT '',
  last_message_sender TEXT NOT NULL DEFAULT '',
  last_message_at_ms INTEGER NOT NULL DEFAULT 0,
  last_message_seq INTEGER NOT NULL DEFAULT 0
))";

constexpr char kMessagesSchema[] = R"(
CREATE TABLE IF NOT EXISTS messages (
  id TEXT NOT NULL,
  domain_id TEXT NOT NULL DEFAULT '',
  room_id TEXT NOT NULL DEFAULT '',
  channel_id TEXT NOT NULL,
  sender_id TEXT NOT NULL,
  sender_name TEXT NOT NULL,
  sender_avatar_file_id TEXT NOT NULL DEFAULT '',
  body TEXT NOT NULL,
  kind TEXT NOT NULL DEFAULT 'text',
  attachments TEXT NOT NULL DEFAULT '[]',
  created_at_ms INTEGER NOT NULL DEFAULT 0,
  server_seq INTEGER NOT NULL DEFAULT 0,
  status TEXT NOT NULL DEFAULT 'sent',
  PRIMARY KEY (channel_id, id)
))";

constexpr char kMessagesSeqIndex[] =
    "CREATE INDEX IF NOT EXISTS idx_messages_channel_seq "
    "ON messages(channel_id, server_seq)";

constexpr char kMessagesSentCreatedIndex[] =
    "CREATE INDEX IF NOT EXISTS idx_messages_sent_created "
    "ON messages(status, created_at_ms)";

constexpr char kUserProfilesSchema[] = R"(
CREATE TABLE IF NOT EXISTS user_profiles (
  user_id TEXT PRIMARY KEY,
  display_name TEXT NOT NULL DEFAULT '',
  avatar_file_id TEXT NOT NULL DEFAULT '',
  profile_updated_at INTEGER NOT NULL DEFAULT 0,
  last_checked_at INTEGER NOT NULL DEFAULT 0
))";

constexpr char kUserStickersSchema[] = R"(
CREATE TABLE IF NOT EXISTS user_stickers (
  id TEXT PRIMARY KEY,
  file_id TEXT NOT NULL,
  name TEXT NOT NULL DEFAULT '',
  mime TEXT NOT NULL DEFAULT '',
  size_bytes INTEGER NOT NULL DEFAULT 0,
  created_at INTEGER NOT NULL DEFAULT 0
))";

constexpr int kMaxMessagesPerChannel = 500;
constexpr int64_t kMaxTotalMessageBytes = 16 * 1024 * 1024;
constexpr int kPruneBatchSize = 200;

constexpr char kInsertChannelSql[] = R"(
INSERT OR IGNORE INTO channels
  (id, domain_id, room_id, name, kind, capacity, member_count, joined,
   can_send_text, can_join_voice, can_share_screen, can_manage, created_at_ms,
   unread_count, mention_count, last_read_seq, last_message_preview,
   last_message_sender, last_message_at_ms, last_message_seq)
VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
)";

constexpr char kUpdateChannelSql[] = R"(
UPDATE channels SET
  domain_id = ?,
  room_id = ?,
  name = ?,
  kind = ?,
  capacity = ?,
  member_count = ?,
  joined = ?,
  can_send_text = ?,
  can_join_voice = ?,
  can_share_screen = ?,
  can_manage = ?,
  created_at_ms = ?,
  unread_count = ?,
  mention_count = ?,
  last_read_seq = ?,
  last_message_preview = ?,
  last_message_sender = ?,
  last_message_at_ms = ?,
  last_message_seq = ?
WHERE id = ?
)";

constexpr char kLoadChannelsSql[] = R"(
SELECT id, domain_id, room_id, name, kind, capacity, member_count, joined,
       can_send_text, can_join_voice, can_share_screen, can_manage,
       created_at_ms, unread_count, mention_count, last_read_seq,
       last_message_preview, last_message_sender, last_message_at_ms,
       last_message_seq
FROM channels
WHERE room_id = ?
ORDER BY created_at_ms, id
)";

constexpr char kLoadMessagesSql[] = R"(
SELECT id, domain_id, room_id, channel_id, sender_id, sender_name,
       sender_avatar_file_id, body, kind, attachments, created_at_ms,
       server_seq, status
FROM messages
WHERE channel_id = ? AND server_seq > 0
ORDER BY server_seq DESC
LIMIT ?
)";

constexpr char kLoadPendingMessagesSql[] = R"(
SELECT id, domain_id, room_id, channel_id, sender_id, sender_name,
       sender_avatar_file_id, body, kind, attachments, created_at_ms,
       server_seq, status
FROM messages
WHERE channel_id = ? AND server_seq = 0
ORDER BY created_at_ms
)";

constexpr char kGetLastSeqSql[] =
    "SELECT last_seq FROM channels WHERE id = ?";

constexpr char kSetLastSeqSql[] = R"(
UPDATE channels
SET last_seq = CASE WHEN last_seq < ? THEN ? ELSE last_seq END
WHERE id = ?
)";

constexpr char kUpsertMessageSql[] = R"(
INSERT OR REPLACE INTO messages
  (id, domain_id, room_id, channel_id, sender_id, sender_name,
   sender_avatar_file_id, body, kind, attachments, created_at_ms, server_seq,
   status)
VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
)";

constexpr char kDeleteMessageSql[] =
    "DELETE FROM messages WHERE channel_id = ? AND id = ?";
constexpr char kClearMessagesSql[] = "DELETE FROM messages";
constexpr char kClearChannelsSql[] = "DELETE FROM channels";
constexpr char kClearUserProfilesSql[] = "DELETE FROM user_profiles";

constexpr char kLoadUserProfilesSql[] = R"(
SELECT user_id, display_name, avatar_file_id, profile_updated_at,
       last_checked_at
FROM user_profiles
)";

constexpr char kUpsertUserProfileSql[] = R"(
INSERT OR REPLACE INTO user_profiles
  (user_id, display_name, avatar_file_id, profile_updated_at, last_checked_at)
VALUES (?, ?, ?, ?, ?)
)";

constexpr char kClearUserStickersSql[] = "DELETE FROM user_stickers";

constexpr char kLoadUserStickersSql[] = R"(
SELECT id, file_id, name, mime, size_bytes, created_at
FROM user_stickers
ORDER BY created_at DESC, id DESC
)";

constexpr char kInsertUserStickerSql[] = R"(
INSERT OR REPLACE INTO user_stickers
  (id, file_id, name, mime, size_bytes, created_at)
VALUES (?, ?, ?, ?, ?, ?)
)";

std::string StatusToString(MessageStatus status) {
  switch (status) {
    case MessageStatus::kPending:
      return "pending";
    case MessageStatus::kSent:
      return "sent";
    case MessageStatus::kFailed:
      return "failed";
  }
  return "sent";
}

MessageStatus StatusFromString(const std::string& status) {
  if (status == "pending") {
    return MessageStatus::kPending;
  }
  if (status == "failed") {
    return MessageStatus::kFailed;
  }
  return MessageStatus::kSent;
}

base::Value::Dict AttachmentToValue(const Attachment& attachment) {
  base::Value::Dict dict;
  dict.Set("file_id", attachment.file_id);
  dict.Set("kind", MessageKindToString(attachment.kind));
  dict.Set("name", attachment.name);
  dict.Set("mime", attachment.mime);
  dict.Set("size", static_cast<double>(attachment.size_bytes));
  dict.Set("width", attachment.width);
  dict.Set("height", attachment.height);
  dict.Set("duration_ms", static_cast<double>(attachment.duration_ms));
  dict.Set("thumbnail_url", attachment.thumbnail_url);
  dict.Set("download_url", attachment.download_url);
  dict.Set("sha256", attachment.sha256);
  dict.Set("sticker", attachment.sticker);
  return dict;
}

std::string AttachmentsToJson(const std::vector<Attachment>& attachments) {
  base::Value::List list;
  for (const Attachment& attachment : attachments) {
    list.Append(AttachmentToValue(attachment));
  }
  base::Value value(std::move(list));
  std::optional<std::string> json = base::WriteJson(value);
  return json ? *json : std::string("[]");
}

void AttachmentsFromJson(const std::string& json,
                         std::vector<Attachment>* attachments) {
  std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  if (!value || !value->is_list()) {
    return;
  }
  for (const base::Value& item : value->GetList()) {
    const base::Value::Dict* dict = item.GetIfDict();
    if (!dict) {
      continue;
    }
    Attachment attachment;
    if (const std::string* file_id = dict->FindString("file_id")) {
      attachment.file_id = *file_id;
    }
    if (const std::string* kind = dict->FindString("kind")) {
      attachment.kind = MessageKindFromString(*kind);
    }
    if (const std::string* name = dict->FindString("name")) {
      attachment.name = *name;
    }
    if (const std::string* mime = dict->FindString("mime")) {
      attachment.mime = *mime;
    }
    if (std::optional<double> size = dict->FindDouble("size")) {
      attachment.size_bytes = static_cast<int64_t>(*size);
    }
    if (std::optional<int> width = dict->FindInt("width")) {
      attachment.width = *width;
    }
    if (std::optional<int> height = dict->FindInt("height")) {
      attachment.height = *height;
    }
    if (std::optional<double> duration = dict->FindDouble("duration_ms")) {
      attachment.duration_ms = static_cast<int64_t>(*duration);
    }
    if (const std::string* url = dict->FindString("thumbnail_url")) {
      attachment.thumbnail_url = *url;
    }
    if (const std::string* url = dict->FindString("download_url")) {
      attachment.download_url = *url;
    }
    if (const std::string* sha256 = dict->FindString("sha256")) {
      attachment.sha256 = *sha256;
    }
    attachment.sticker = dict->FindBool("sticker").value_or(false);
    attachments->push_back(std::move(attachment));
  }
}

bool ReadMessage(sql::Statement* statement, Message* message) {
  message->id = statement->ColumnString(0);
  message->domain_id = statement->ColumnString(1);
  message->room_id = statement->ColumnString(2);
  message->channel_id = statement->ColumnString(3);
  message->sender_id = statement->ColumnString(4);
  message->sender_name = statement->ColumnString(5);
  message->sender_avatar_file_id = statement->ColumnString(6);
  message->body = statement->ColumnString(7);
  message->kind = MessageKindFromString(statement->ColumnString(8));
  message->attachments.clear();
  AttachmentsFromJson(statement->ColumnString(9), &message->attachments);
  message->created_at_ms = statement->ColumnInt64(10);
  message->server_seq = statement->ColumnInt64(11);
  message->status = StatusFromString(statement->ColumnString(12));
  return !message->id.empty();
}

}  // namespace

class SQLiteMessageStore::Core
    : public base::RefCountedThreadSafe<SQLiteMessageStore::Core> {
 public:
  explicit Core(base::FilePath db_path) : db_path_(std::move(db_path)) {}

  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;

  void Initialize(BoolCallback callback);
  void LoadChannels(const std::string& room_id, ChannelsCallback callback);
  void SaveChannels(const std::string& room_id, std::vector<Channel> channels);
  void LoadMessages(const std::string& channel_id,
                    int limit,
                    MessagesCallback callback);
  void SetLastSeq(const std::string& channel_id, int64_t last_seq);
  void UpsertMessage(Message message);
  void DeleteMessage(const std::string& channel_id,
                     const std::string& message_id);
  void UpdateSenderProfile(const std::string& sender_id,
                           const std::string& display_name,
                           const std::string& avatar_file_id);
  void LoadUserProfiles(UserProfilesCallback callback);
  void UpsertUserProfile(UserProfile profile);
  void LoadUserStickers(UserStickersCallback callback);
  void ReplaceUserStickers(std::vector<UserSticker> stickers);
  void ClearAll();

 private:
  friend class base::RefCountedThreadSafe<SQLiteMessageStore::Core>;
  ~Core() = default;

  bool InitializeSync();
  bool CreateSchema();
  bool EnsureMessageColumns();
  bool EnsureChannelColumns();
  std::vector<Channel> LoadChannelsSync(const std::string& room_id);
  std::vector<Message> LoadMessagesSync(const std::string& channel_id,
                                        int limit);
  int64_t GetLastSeq(const std::string& channel_id);
  void PruneMessages();
  void PruneChannelMessages(const std::string& channel_id);
  void PruneGlobalMessages();
  int64_t GetSentMessageBytes();

  base::FilePath db_path_;
  sql::Database db_{sql::Database::Tag("VeloMessages")};
  sql::MetaTable meta_table_;
  bool initialized_ = false;
};

void SQLiteMessageStore::Core::Initialize(BoolCallback callback) {
  std::move(callback).Run(InitializeSync());
}

bool SQLiteMessageStore::Core::InitializeSync() {
  if (initialized_) {
    return true;
  }
  if (db_path_.empty() || !base::CreateDirectory(db_path_.DirName())) {
    LOG(ERROR) << "[velo.store] cannot create message db directory";
    return false;
  }
  if (!db_.Open(db_path_)) {
    LOG(ERROR) << "[velo.store] cannot open message db " << db_path_.value();
    return false;
  }
  if (!meta_table_.Init(&db_, /*version=*/1, /*compatible_version=*/1)) {
    LOG(ERROR) << "[velo.store] cannot init message db meta table";
    return false;
  }
  if (!CreateSchema()) {
    return false;
  }
  if (!EnsureMessageColumns()) {
    return false;
  }
  if (!EnsureChannelColumns()) {
    return false;
  }
  // 旧版本的 last_seq 可能已经跳到过实时消息，留下未补齐的中间缺口。
  // 升级后重算一次连续加载游标，避免继续从错误的 after_seq 开始同步。
  int64_t user_version = 0;
  sql::Statement version(
      db_.GetUniqueStatement("PRAGMA user_version"));
  if (version.is_valid() && version.Step()) {
    user_version = version.ColumnInt64(0);
  }
  if (user_version < 1) {
    // 旧缓存可能带着不连续的历史；清理服务端消息，首次打开从最新页重新加载。
    if (!db_.Execute("DELETE FROM messages WHERE server_seq > 0") ||
        !db_.Execute("UPDATE channels SET last_seq = 0") ||
        !db_.Execute("PRAGMA user_version = 1")) {
      LOG(ERROR) << "[velo.store] reset channel sync cursor failed";
      return false;
    }
  }
  initialized_ = true;
  LOG(INFO) << "[velo.store] message db ready " << db_path_.value();
  PruneMessages();
  return true;
}

bool SQLiteMessageStore::Core::CreateSchema() {
  if (!db_.Execute(kChannelsSchema)) {
    LOG(ERROR) << "[velo.store] create channels schema failed";
    return false;
  }
  if (!db_.Execute(kMessagesSchema)) {
    LOG(ERROR) << "[velo.store] create messages schema failed";
    return false;
  }
  if (!db_.Execute(kMessagesSeqIndex)) {
    LOG(ERROR) << "[velo.store] create messages index failed";
    return false;
  }
  if (!db_.Execute(kMessagesSentCreatedIndex)) {
    LOG(ERROR) << "[velo.store] create sent-created index failed";
    return false;
  }
  if (!db_.Execute(kUserProfilesSchema)) {
    LOG(ERROR) << "[velo.store] create user profiles schema failed";
    return false;
  }
  if (!db_.Execute(kUserStickersSchema)) {
    LOG(ERROR) << "[velo.store] create user stickers schema failed";
    return false;
  }
  return true;
}

bool SQLiteMessageStore::Core::EnsureMessageColumns() {
  sql::Statement statement(db_.GetUniqueStatement("PRAGMA table_info(messages)"));
  if (!statement.is_valid()) {
    LOG(ERROR) << "[velo.store] cannot inspect messages schema";
    return false;
  }
  bool has_avatar_file_id = false;
  while (statement.Step()) {
    if (statement.ColumnString(1) == "sender_avatar_file_id") {
      has_avatar_file_id = true;
      break;
    }
  }
  if (!has_avatar_file_id) {
    if (!db_.Execute(
            "ALTER TABLE messages ADD COLUMN sender_avatar_file_id TEXT NOT "
            "NULL DEFAULT ''")) {
      LOG(ERROR) << "[velo.store] add messages sender_avatar_file_id failed";
      return false;
    }
  }
  return true;
}

bool SQLiteMessageStore::Core::EnsureChannelColumns() {
  sql::Statement statement(db_.GetUniqueStatement("PRAGMA table_info(channels)"));
  if (!statement.is_valid()) {
    LOG(ERROR) << "[velo.store] cannot inspect channels schema";
    return false;
  }
  std::set<std::string> columns;
  while (statement.Step()) {
    columns.insert(statement.ColumnString(1));
  }
  const struct {
    const char* name;
    const char* definition;
  } kColumns[] = {
      {"unread_count", "INTEGER NOT NULL DEFAULT 0"},
      {"mention_count", "INTEGER NOT NULL DEFAULT 0"},
      {"last_read_seq", "INTEGER NOT NULL DEFAULT 0"},
      {"last_message_preview", "TEXT NOT NULL DEFAULT ''"},
      {"last_message_sender", "TEXT NOT NULL DEFAULT ''"},
      {"last_message_at_ms", "INTEGER NOT NULL DEFAULT 0"},
      {"last_message_seq", "INTEGER NOT NULL DEFAULT 0"},
  };
  for (const auto& column : kColumns) {
    if (columns.contains(column.name)) {
      continue;
    }
    const std::string sql =
        std::string("ALTER TABLE channels ADD COLUMN ") + column.name + " " +
        column.definition;
    if (!db_.Execute(sql)) {
      LOG(ERROR) << "[velo.store] add channels column failed: " << column.name;
      return false;
    }
  }
  return true;
}

void SQLiteMessageStore::Core::LoadChannels(const std::string& room_id,
                                            ChannelsCallback callback) {
  std::move(callback).Run(LoadChannelsSync(room_id));
}

std::vector<Channel> SQLiteMessageStore::Core::LoadChannelsSync(
    const std::string& room_id) {
  std::vector<Channel> channels;
  if (!InitializeSync()) {
    return channels;
  }
  sql::Statement statement(db_.GetUniqueStatement(kLoadChannelsSql));
  if (!statement.is_valid()) {
    return channels;
  }
  statement.BindString(0, room_id);
  while (statement.Step()) {
    Channel channel;
    channel.id = statement.ColumnString(0);
    channel.domain_id = statement.ColumnString(1);
    channel.room_id = statement.ColumnString(2);
    channel.name = statement.ColumnString(3);
    channel.kind = ChannelKindFromString(statement.ColumnString(4));
    channel.capacity = statement.ColumnInt(5);
    channel.member_count = statement.ColumnInt(6);
    channel.joined = statement.ColumnInt(7) != 0;
    channel.permissions.can_send_text = statement.ColumnInt(8) != 0;
    channel.permissions.can_join_voice = statement.ColumnInt(9) != 0;
    channel.permissions.can_share_screen = statement.ColumnInt(10) != 0;
    channel.permissions.can_manage = statement.ColumnInt(11) != 0;
    channel.created_at_ms = statement.ColumnInt64(12);
    channel.unread_count = statement.ColumnInt(13);
    channel.mention_count = statement.ColumnInt(14);
    channel.last_read_seq = statement.ColumnInt64(15);
    channel.last_message_preview = statement.ColumnString(16);
    channel.last_message_sender_name = statement.ColumnString(17);
    channel.last_message_at_ms = statement.ColumnInt64(18);
    channel.last_message_seq = statement.ColumnInt64(19);
    channels.push_back(std::move(channel));
  }
  return channels;
}

void SQLiteMessageStore::Core::SaveChannels(
    const std::string& room_id,
    std::vector<Channel> channels) {
  if (!InitializeSync()) {
    return;
  }
  sql::Transaction transaction(&db_);
  if (!transaction.Begin()) {
    LOG(ERROR) << "[velo.store] begin save channels failed";
    return;
  }
  for (const Channel& channel : channels) {
    if (channel.id.empty()) {
      continue;
    }
    const std::string channel_room =
        channel.room_id.empty() ? room_id : channel.room_id;
    sql::Statement insert(db_.GetUniqueStatement(kInsertChannelSql));
    if (!insert.is_valid()) {
      LOG(ERROR) << "[velo.store] invalid insert channel SQL: "
                 << db_.GetErrorMessage();
      continue;
    }
    insert.BindString(0, channel.id);
    insert.BindString(1, channel.domain_id);
    insert.BindString(2, channel_room);
    insert.BindString(3, channel.name);
    insert.BindString(4, ChannelKindToString(channel.kind));
    insert.BindInt(5, channel.capacity);
    insert.BindInt(6, channel.member_count);
    insert.BindInt(7, channel.joined ? 1 : 0);
    insert.BindInt(8, channel.permissions.can_send_text ? 1 : 0);
    insert.BindInt(9, channel.permissions.can_join_voice ? 1 : 0);
    insert.BindInt(10, channel.permissions.can_share_screen ? 1 : 0);
    insert.BindInt(11, channel.permissions.can_manage ? 1 : 0);
    insert.BindInt64(12, channel.created_at_ms);
    insert.BindInt(13, channel.unread_count);
    insert.BindInt(14, channel.mention_count);
    insert.BindInt64(15, channel.last_read_seq);
    insert.BindString(16, channel.last_message_preview);
    insert.BindString(17, channel.last_message_sender_name);
    insert.BindInt64(18, channel.last_message_at_ms);
    insert.BindInt64(19, channel.last_message_seq);
    if (!insert.Run()) {
      LOG(ERROR) << "[velo.store] insert channel failed " << channel.id;
      continue;
    }

    sql::Statement update(db_.GetUniqueStatement(kUpdateChannelSql));
    if (!update.is_valid()) {
      LOG(ERROR) << "[velo.store] invalid update channel SQL: "
                 << db_.GetErrorMessage();
      continue;
    }
    update.BindString(0, channel.domain_id);
    update.BindString(1, channel_room);
    update.BindString(2, channel.name);
    update.BindString(3, ChannelKindToString(channel.kind));
    update.BindInt(4, channel.capacity);
    update.BindInt(5, channel.member_count);
    update.BindInt(6, channel.joined ? 1 : 0);
    update.BindInt(7, channel.permissions.can_send_text ? 1 : 0);
    update.BindInt(8, channel.permissions.can_join_voice ? 1 : 0);
    update.BindInt(9, channel.permissions.can_share_screen ? 1 : 0);
    update.BindInt(10, channel.permissions.can_manage ? 1 : 0);
    update.BindInt64(11, channel.created_at_ms);
    update.BindInt(12, channel.unread_count);
    update.BindInt(13, channel.mention_count);
    update.BindInt64(14, channel.last_read_seq);
    update.BindString(15, channel.last_message_preview);
    update.BindString(16, channel.last_message_sender_name);
    update.BindInt64(17, channel.last_message_at_ms);
    update.BindInt64(18, channel.last_message_seq);
    update.BindString(19, channel.id);
    if (!update.Run()) {
      LOG(ERROR) << "[velo.store] update channel failed " << channel.id;
    }
  }
  if (!transaction.Commit()) {
    LOG(ERROR) << "[velo.store] commit save channels failed";
  }
}

void SQLiteMessageStore::Core::LoadMessages(const std::string& channel_id,
                                            int limit,
                                            MessagesCallback callback) {
  std::vector<Message> messages = LoadMessagesSync(channel_id, limit);
  const int64_t last_seq = GetLastSeq(channel_id);
  std::move(callback).Run(std::move(messages), last_seq);
}

std::vector<Message> SQLiteMessageStore::Core::LoadMessagesSync(
    const std::string& channel_id,
    int limit) {
  std::vector<Message> messages;
  if (!InitializeSync()) {
    return messages;
  }
  const int safe_limit = std::min(std::max(limit, 1), 500);

  sql::Statement statement(db_.GetUniqueStatement(kLoadMessagesSql));
  if (statement.is_valid()) {
    statement.BindString(0, channel_id);
    statement.BindInt(1, safe_limit);
    while (statement.Step()) {
      Message message;
      if (ReadMessage(&statement, &message)) {
        messages.push_back(std::move(message));
      }
    }
  }
  std::reverse(messages.begin(), messages.end());

  sql::Statement pending(db_.GetUniqueStatement(kLoadPendingMessagesSql));
  if (pending.is_valid()) {
    pending.BindString(0, channel_id);
    while (pending.Step()) {
      Message message;
      if (ReadMessage(&pending, &message)) {
        messages.push_back(std::move(message));
      }
    }
  }
  return messages;
}

int64_t SQLiteMessageStore::Core::GetLastSeq(
    const std::string& channel_id) {
  sql::Statement statement(db_.GetUniqueStatement(kGetLastSeqSql));
  if (!statement.is_valid()) {
    return 0;
  }
  statement.BindString(0, channel_id);
  if (!statement.Step()) {
    return 0;
  }
  return statement.ColumnInt64(0);
}

void SQLiteMessageStore::Core::SetLastSeq(const std::string& channel_id,
                                          int64_t last_seq) {
  if (last_seq <= 0 || !InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kSetLastSeqSql));
  if (!statement.is_valid()) {
    return;
  }
  statement.BindInt64(0, last_seq);
  statement.BindInt64(1, last_seq);
  statement.BindString(2, channel_id);
  statement.Run();
}

void SQLiteMessageStore::Core::UpsertMessage(Message message) {
  if (message.id.empty() || message.channel_id.empty() || !InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kUpsertMessageSql));
  if (!statement.is_valid()) {
    LOG(ERROR) << "[velo.store] invalid upsert message SQL: "
               << db_.GetErrorMessage();
    return;
  }
  statement.BindString(0, message.id);
  statement.BindString(1, message.domain_id);
  statement.BindString(2, message.room_id);
  statement.BindString(3, message.channel_id);
  statement.BindString(4, message.sender_id);
  statement.BindString(5, message.sender_name);
  statement.BindString(6, message.sender_avatar_file_id);
  statement.BindString(7, message.body);
  statement.BindString(8, MessageKindToString(message.kind));
  statement.BindString(9, AttachmentsToJson(message.attachments));
  statement.BindInt64(10, message.created_at_ms);
  statement.BindInt64(11, message.server_seq);
  statement.BindString(12, StatusToString(message.status));
  if (!statement.Run()) {
    LOG(ERROR) << "[velo.store] upsert message failed " << message.id;
  }

  if (message.server_seq > 0) {
    SetLastSeq(message.channel_id, message.server_seq);
  }
  PruneMessages();
}

void SQLiteMessageStore::Core::PruneMessages() {
  sql::Statement channels(
      db_.GetUniqueStatement("SELECT DISTINCT channel_id FROM messages"));
  if (!channels.is_valid()) {
    return;
  }
  std::vector<std::string> channel_ids;
  while (channels.Step()) {
    channel_ids.push_back(channels.ColumnString(0));
  }
  for (const std::string& channel_id : channel_ids) {
    PruneChannelMessages(channel_id);
  }
  PruneGlobalMessages();
}

void SQLiteMessageStore::Core::PruneChannelMessages(
    const std::string& channel_id) {
  sql::Statement prune(db_.GetUniqueStatement(
      R"(
DELETE FROM messages
WHERE rowid IN (
  SELECT rowid FROM messages
  WHERE channel_id = ? AND status = 'sent'
  ORDER BY server_seq DESC
  LIMIT -1 OFFSET ?
)
)"));
  if (!prune.is_valid()) {
    return;
  }
  prune.BindString(0, channel_id);
  prune.BindInt(1, kMaxMessagesPerChannel);
  prune.Run();
}

void SQLiteMessageStore::Core::PruneGlobalMessages() {
  while (GetSentMessageBytes() > kMaxTotalMessageBytes) {
    sql::Statement prune(db_.GetUniqueStatement(
        R"(
DELETE FROM messages
WHERE rowid IN (
  SELECT rowid FROM messages
  WHERE status = 'sent'
  ORDER BY created_at_ms, server_seq
  LIMIT ?
)
)"));
    if (!prune.is_valid()) {
      return;
    }
    prune.BindInt(0, kPruneBatchSize);
    if (!prune.Run() || db_.GetLastChangeCount() == 0) {
      return;
    }
  }
}

int64_t SQLiteMessageStore::Core::GetSentMessageBytes() {
  sql::Statement size(db_.GetUniqueStatement(
      "SELECT COALESCE(SUM(length(body) + length(attachments) + 512), 0) "
      "FROM messages WHERE status = 'sent'"));
  if (!size.is_valid() || !size.Step()) {
    return 0;
  }
  return size.ColumnInt64(0);
}

void SQLiteMessageStore::Core::DeleteMessage(const std::string& channel_id,
                                             const std::string& message_id) {
  if (!InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kDeleteMessageSql));
  if (!statement.is_valid()) {
    return;
  }
  statement.BindString(0, channel_id);
  statement.BindString(1, message_id);
  statement.Run();
}

void SQLiteMessageStore::Core::UpdateSenderProfile(
    const std::string& sender_id,
    const std::string& display_name,
    const std::string& avatar_file_id) {
  if (sender_id.empty() || !InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(
      "UPDATE messages SET sender_name = ?, sender_avatar_file_id = ? "
      "WHERE sender_id = ?"));
  if (!statement.is_valid()) {
    LOG(ERROR) << "[velo.store] invalid update sender profile SQL: "
               << db_.GetErrorMessage();
    return;
  }
  statement.BindString(0, display_name);
  statement.BindString(1, avatar_file_id);
  statement.BindString(2, sender_id);
  statement.Run();
}

void SQLiteMessageStore::Core::LoadUserProfiles(UserProfilesCallback callback) {
  std::vector<UserProfile> profiles;
  if (InitializeSync()) {
    sql::Statement statement(db_.GetUniqueStatement(kLoadUserProfilesSql));
    if (statement.is_valid()) {
      while (statement.Step()) {
        UserProfile profile;
        profile.user_id = statement.ColumnString(0);
        profile.display_name = statement.ColumnString(1);
        profile.avatar_file_id = statement.ColumnString(2);
        profile.profile_updated_at = statement.ColumnInt64(3);
        profile.last_checked_at = statement.ColumnInt64(4);
        profiles.push_back(std::move(profile));
      }
    }
  }
  std::move(callback).Run(std::move(profiles));
}

void SQLiteMessageStore::Core::UpsertUserProfile(UserProfile profile) {
  if (profile.user_id.empty() || !InitializeSync()) {
    return;
  }
  sql::Statement statement(db_.GetUniqueStatement(kUpsertUserProfileSql));
  if (!statement.is_valid()) {
    LOG(ERROR) << "[velo.store] invalid upsert user profile SQL: "
               << db_.GetErrorMessage();
    return;
  }
  statement.BindString(0, profile.user_id);
  statement.BindString(1, profile.display_name);
  statement.BindString(2, profile.avatar_file_id);
  statement.BindInt64(3, profile.profile_updated_at);
  statement.BindInt64(4, profile.last_checked_at);
  if (!statement.Run()) {
    LOG(ERROR) << "[velo.store] upsert user profile failed " << profile.user_id;
  }
}

void SQLiteMessageStore::Core::LoadUserStickers(
    UserStickersCallback callback) {
  std::vector<UserSticker> stickers;
  if (InitializeSync()) {
    sql::Statement statement(db_.GetUniqueStatement(kLoadUserStickersSql));
    if (statement.is_valid()) {
      while (statement.Step()) {
        UserSticker sticker;
        sticker.id = statement.ColumnString(0);
        sticker.file_id = statement.ColumnString(1);
        sticker.name = statement.ColumnString(2);
        sticker.mime = statement.ColumnString(3);
        sticker.size_bytes = statement.ColumnInt64(4);
        sticker.created_at = statement.ColumnInt64(5);
        stickers.push_back(std::move(sticker));
      }
    }
  }
  std::move(callback).Run(std::move(stickers));
}

void SQLiteMessageStore::Core::ReplaceUserStickers(
    std::vector<UserSticker> stickers) {
  if (!InitializeSync()) {
    return;
  }
  sql::Transaction transaction(&db_);
  if (!transaction.Begin()) {
    return;
  }
  if (!db_.Execute(kClearUserStickersSql)) {
    LOG(ERROR) << "[velo.store] clear user stickers failed";
    return;
  }
  for (const UserSticker& sticker : stickers) {
    if (sticker.id.empty() || sticker.file_id.empty()) {
      continue;
    }
    sql::Statement insert(db_.GetUniqueStatement(kInsertUserStickerSql));
    if (!insert.is_valid()) {
      continue;
    }
    insert.BindString(0, sticker.id);
    insert.BindString(1, sticker.file_id);
    insert.BindString(2, sticker.name);
    insert.BindString(3, sticker.mime);
    insert.BindInt64(4, sticker.size_bytes);
    insert.BindInt64(5, sticker.created_at);
    insert.Run();
  }
  transaction.Commit();
}

void SQLiteMessageStore::Core::ClearAll() {
  if (!InitializeSync()) {
    return;
  }
  sql::Transaction transaction(&db_);
  if (!transaction.Begin()) {
    return;
  }
  if (!db_.Execute(kClearMessagesSql) || !db_.Execute(kClearChannelsSql) ||
      !db_.Execute(kClearUserProfilesSql) ||
      !db_.Execute(kClearUserStickersSql)) {
    LOG(ERROR) << "[velo.store] clear message db failed";
    return;
  }
  transaction.Commit();
}

SQLiteMessageStore::SQLiteMessageStore(base::FilePath db_path)
    : core_(base::MakeRefCounted<Core>(std::move(db_path))),
      task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE})) {}

SQLiteMessageStore::~SQLiteMessageStore() {
  if (task_runner_ && core_) {
    task_runner_->ReleaseSoon(FROM_HERE, std::move(core_));
  }
}

void SQLiteMessageStore::Initialize(BoolCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, BoolCallback callback) {
            core->Initialize(std::move(callback));
          },
          std::move(core),
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

void SQLiteMessageStore::LoadChannels(const std::string& room_id,
                                      ChannelsCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::string room_id,
             ChannelsCallback callback) {
            core->LoadChannels(room_id, std::move(callback));
          },
          std::move(core), room_id,
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

void SQLiteMessageStore::SaveChannels(const std::string& room_id,
                                      std::vector<Channel> channels) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::string room_id,
             std::vector<Channel> channels) {
            core->SaveChannels(room_id, std::move(channels));
          },
          std::move(core), room_id, std::move(channels)));
}

void SQLiteMessageStore::LoadMessages(const std::string& channel_id,
                                      int limit,
                                      MessagesCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::string channel_id, int limit,
             MessagesCallback callback) {
            core->LoadMessages(channel_id, limit, std::move(callback));
          },
          std::move(core), channel_id, limit,
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

void SQLiteMessageStore::SetLastSeq(const std::string& channel_id,
                                    int64_t last_seq) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::string channel_id,
             int64_t last_seq) { core->SetLastSeq(channel_id, last_seq); },
          std::move(core), channel_id, last_seq));
}

void SQLiteMessageStore::UpsertMessage(Message message) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, Message message) {
            core->UpsertMessage(std::move(message));
          },
          std::move(core), std::move(message)));
}

void SQLiteMessageStore::DeleteMessage(const std::string& channel_id,
                                       const std::string& message_id) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::string channel_id,
             std::string message_id) {
            core->DeleteMessage(channel_id, message_id);
          },
          std::move(core), channel_id, message_id));
}

void SQLiteMessageStore::UpdateSenderProfile(
    const std::string& sender_id,
    const std::string& display_name,
    const std::string& avatar_file_id) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::string sender_id,
             std::string display_name, std::string avatar_file_id) {
            core->UpdateSenderProfile(sender_id, display_name, avatar_file_id);
          },
          std::move(core), sender_id, display_name, avatar_file_id));
}

void SQLiteMessageStore::LoadUserProfiles(UserProfilesCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, UserProfilesCallback callback) {
            core->LoadUserProfiles(std::move(callback));
          },
          std::move(core),
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

void SQLiteMessageStore::UpsertUserProfile(UserProfile profile) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, UserProfile profile) {
            core->UpsertUserProfile(std::move(profile));
          },
          std::move(core), std::move(profile)));
}

void SQLiteMessageStore::LoadUserStickers(UserStickersCallback callback) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, UserStickersCallback callback) {
            core->LoadUserStickers(std::move(callback));
          },
          std::move(core),
          base::BindPostTask(base::SequencedTaskRunner::GetCurrentDefault(),
                             std::move(callback))));
}

void SQLiteMessageStore::ReplaceUserStickers(
    std::vector<UserSticker> stickers) {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core, std::vector<UserSticker> stickers) {
            core->ReplaceUserStickers(std::move(stickers));
          },
          std::move(core), std::move(stickers)));
}

void SQLiteMessageStore::ClearAll() {
  scoped_refptr<Core> core = core_;
  task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<Core> core) { core->ClearAll(); },
          std::move(core)));
}

}  // namespace velo
