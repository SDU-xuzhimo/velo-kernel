// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/messaging/message.h"

namespace velo {

std::string MessageKindToString(MessageKind kind) {
  switch (kind) {
    case MessageKind::kText:
      return "text";
    case MessageKind::kImage:
      return "image";
    case MessageKind::kVideo:
      return "video";
    case MessageKind::kFile:
      return "file";
  }
  return "text";
}

MessageKind MessageKindFromString(const std::string& value) {
  if (value == "image") {
    return MessageKind::kImage;
  }
  if (value == "video") {
    return MessageKind::kVideo;
  }
  if (value == "file") {
    return MessageKind::kFile;
  }
  return MessageKind::kText;
}

Attachment::Attachment() = default;
Attachment::Attachment(const Attachment&) = default;
Attachment& Attachment::operator=(const Attachment&) = default;
Attachment::~Attachment() = default;

MessageDraft::MessageDraft() = default;
MessageDraft::MessageDraft(const MessageDraft&) = default;
MessageDraft& MessageDraft::operator=(const MessageDraft&) = default;
MessageDraft::~MessageDraft() = default;

Message::Message() = default;
Message::Message(const Message&) = default;
Message& Message::operator=(const Message&) = default;
Message::~Message() = default;

}  // namespace velo
