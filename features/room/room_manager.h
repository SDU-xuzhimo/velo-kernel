// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_ROOM_ROOM_MANAGER_H_
#define VELO_FEATURES_ROOM_ROOM_MANAGER_H_

#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/features/room/room.h"

namespace velo {

// Room 是文本/语音/屏幕共享共享的领域；RoomManager 负责 join/leave 与房间状态。
class RoomManager : public SignalingClient::Handler,
                    public SignalingClient::Observer {
 public:
  class Observer {
   public:
    virtual ~Observer() = default;
    virtual void OnRoomJoined(const Room& room) = 0;
    virtual void OnRoomLeft() = 0;
  };

  RoomManager(SignalingClient* signaling, EventDispatcher* dispatcher);
  RoomManager(const RoomManager&) = delete;
  RoomManager& operator=(const RoomManager&) = delete;
  ~RoomManager() override;

  void Join(const std::string& room_id);
  void Leave();
  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  const Room& current_room() const { return room_; }
  bool joined() const { return joined_; }

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

  // SignalingClient::Observer:
  void OnSignalingStateChanged(SignalingClient::State state) override;

 private:
  void SendJoin();
  void NotifyJoined();
  void NotifyLeft();

  raw_ptr<SignalingClient> signaling_;
  raw_ptr<EventDispatcher> dispatcher_;
  std::vector<raw_ptr<Observer>> observers_;
  Room room_;
  bool joined_ = false;
};

}  // namespace velo

#endif  // VELO_FEATURES_ROOM_ROOM_MANAGER_H_
