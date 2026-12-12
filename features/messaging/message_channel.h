// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_H_
#define VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_H_

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/session_provider.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/features/messaging/message.h"
#include "velo/features/messaging/user_profile.h"

namespace velo {

class MessageStore;

// 单个频道的消息通道；每个 channel_id 一个实例，历史与序号互不干扰。
class MessageChannel : public SignalingClient::Handler {
 public:
  MessageChannel(SignalingClient* signaling,
                 SessionProvider* session,
                 EventDispatcher* dispatcher,
                 MessageStore* store,
                 UserProfileCache* profile_cache,
                 std::string channel_id,
                 std::string room_id,
                 std::string domain_id);
  MessageChannel(const MessageChannel&) = delete;
  MessageChannel& operator=(const MessageChannel&) = delete;
  ~MessageChannel() override;

  void Open();
  void ReplayMessages();
  void SyncFromLastSeq();
  void LoadOlderHistory();
  // 仅保留最近的若干条消息，用于离开频道后释放内存。
  void TrimMessages(size_t max_messages);
  void DeleteMessage(const std::string& message_id);
  void SendText(const std::string& body);
  void SendAttachment(const Attachment& attachment);
  void SendMessage(const MessageDraft& draft);
  void Clear();
  bool ApplySenderProfile(const std::string& sender_id,
                          const std::string& display_name,
                          const std::string& avatar_file_id);
  // 服务端返回资料后清掉 in-flight 标记，避免同一用户重复请求。
  void OnSenderProfilesReceived(const std::vector<std::string>& user_ids);
  // 资料请求失败时释放 in-flight 标记，允许下一次重试。
  void ClearProfileRequests();

  bool opened() const { return opened_; }
  int64_t last_seq() const { return last_seq_; }
  const std::string& channel_id() const { return channel_id_; }
  const std::string& room_id() const { return room_id_; }
  const std::string& domain_id() const { return domain_id_; }
  const std::vector<Message>& messages() const { return messages_; }

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

 private:
  void OnLocalMessagesLoaded(std::vector<Message> messages, int64_t last_seq);
  void FlushPending();
  bool SendStoredMessage(const Message& message);
  void RequestHistory();
  void RequestLatestHistory();
  void RequestOlderHistory();
  void AdvanceLoadedSeq();
  void MaybeRequestGapFill();
  void UpdateOldestSeq();
  void RequestSenderProfiles();
  void MaybeRequestSenderProfile(const std::string& sender_id);
  void HandleAck(const base::Value::Dict& data);
  void HandleNew(const base::Value::Dict& data);
  void HandleHistory(const base::Value::Dict& data);
  void HandleDeleted(const base::Value::Dict& data);
  void RemoveMessage(const std::string& message_id);

  bool ParseMessage(const base::Value::Dict& data, Message* message) const;
  Message* FindByClientId(const std::string& client_id);
  Message* FindByServerSeq(int64_t server_seq);
  void SortMessages();
  void RebuildIndexes();
  void EmitAdded(const Message& message);
  void EmitUpdated(const Message& message);
  void EmitDeleted(const std::string& message_id);
  void EmitHistoryLoaded(int count, bool has_more);

  raw_ptr<SignalingClient> signaling_;
  raw_ptr<SessionProvider> session_;
  raw_ptr<EventDispatcher> dispatcher_;
  raw_ptr<MessageStore> store_;
  raw_ptr<UserProfileCache> profile_cache_;

  std::string channel_id_;
  std::string room_id_;
  std::string domain_id_;
  enum class HistoryRequestMode {
    kAfter,
    kLatest,
    kBefore,
  };

  // 本地已经连续加载到的最大 server_seq。
  int64_t last_seq_ = 0;
  // 本地已经加载到的最小 server_seq。
  int64_t oldest_seq_ = 0;
  // 通过实时消息或 ACK 看到过的最大 server_seq，可能大于 last_seq_。
  int64_t highest_seen_seq_ = 0;
  bool history_request_in_flight_ = false;
  bool has_more_older_ = false;
  HistoryRequestMode history_mode_ = HistoryRequestMode::kAfter;
  bool opened_ = false;
  std::vector<Message> messages_;
  std::unordered_map<std::string, size_t> message_index_by_id_;
  std::unordered_map<int64_t, size_t> message_index_by_seq_;
  // 已经发出、尚未收到响应的 users.profiles 用户。
  std::set<std::string> profile_requests_in_flight_;
  // 必须是最后一个成员。
  base::WeakPtrFactory<MessageChannel> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_FEATURES_MESSAGING_MESSAGE_CHANNEL_H_
