// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_MESSAGE_H_
#define VELO_FEATURES_MESSAGING_MESSAGE_H_

#include <cstdint>
#include <string>
#include <vector>

namespace velo {

enum class MessageStatus {
  kPending,
  kSent,
  kFailed,
};

enum class MessageKind {
  kText,
  kImage,
  kVideo,
  kFile,
};

std::string MessageKindToString(MessageKind kind);
MessageKind MessageKindFromString(const std::string& value);

struct Attachment {
  Attachment();
  Attachment(const Attachment&);
  Attachment& operator=(const Attachment&);
  ~Attachment();

  std::string file_id;
  MessageKind kind = MessageKind::kFile;
  std::string name;
  std::string mime;
  int64_t size_bytes = 0;
  int width = 0;
  int height = 0;
  int64_t duration_ms = 0;
  std::string thumbnail_url;
  std::string download_url;
  std::string sha256;
  // 图片表情 / 收藏表情：不按普通文件展示名称和大小。
  bool sticker = false;
};

struct MessageDraft {
  MessageDraft();
  MessageDraft(const MessageDraft&);
  MessageDraft& operator=(const MessageDraft&);
  ~MessageDraft();

  std::string body;
  MessageKind kind = MessageKind::kText;
  std::vector<Attachment> attachments;
};

struct Message {
  Message();
  Message(const Message&);
  Message& operator=(const Message&);
  ~Message();

  std::string id;  // client_msg_id
  std::string domain_id;
  std::string room_id;
  std::string channel_id;
  std::string sender_id;
  std::string sender_name;
  std::string sender_avatar_file_id;
  std::string body;
  MessageKind kind = MessageKind::kText;
  std::vector<Attachment> attachments;
  int64_t created_at_ms = 0;
  int64_t server_seq = 0;
  MessageStatus status = MessageStatus::kPending;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_MESSAGE_H_
