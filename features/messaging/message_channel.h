// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_H_
#define VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/features/messaging/message.h"

namespace velo {

// 单个频道的消息通道；每个 channel_id 一个实例，历史与序号互不干扰。
class MessageChannel : public SignalingClient::Handler {
 public:
  MessageChannel(SignalingClient* signaling,
                 SessionProvider* session,
                 EventDispatcher* dispatcher,
                 std::string channel_id,
                 std::string room_id,
                 std::string domain_id);
  MessageChannel(const MessageChannel&) = delete;
  MessageChannel& operator=(const MessageChannel&) = delete;
  ~MessageChannel() override;

  void Open();
  void SendText(const std::string& body);
  void SendMessage(const MessageDraft& draft);
  void Clear();

  const std::string& channel_id() const { return channel_id_; }
  const std::string& room_id() const { return room_id_; }
  const std::string& domain_id() const { return domain_id_; }
  const std::vector<Message>& messages() const { return messages_; }

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

 private:
  void RequestHistory();
  void HandleAck(const base::Value::Dict& data);
  void HandleNew(const base::Value::Dict& data);
  void HandleHistory(const base::Value::Dict& data);

  bool ParseMessage(const base::Value::Dict& data, Message* message) const;
  Message* FindByClientId(const std::string& client_id);
  Message* FindByServerSeq(int64_t server_seq);
  void SortMessages();
  void EmitAdded(const Message& message);
  void EmitUpdated(const Message& message);

  raw_ptr<SignalingClient> signaling_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;

  std::string channel_id_;
  std::string room_id_;
  std::string domain_id_;
  int64_t last_seq_ = 0;
  bool opened_ = false;
  std::vector<Message> messages_;
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_H_
