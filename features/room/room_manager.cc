// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/room/room_manager.h"

#include <algorithm>
#include <optional>

#include "base/json/json_writer.h"

namespace velo {

namespace {

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

}  // namespace

RoomManager::RoomManager(SignalingClient* signaling, EventDispatcher* dispatcher)
    : signaling_(signaling), dispatcher_(dispatcher) {}

RoomManager::~RoomManager() = default;

void RoomManager::Join(const std::string& room_id) {
  if (room_id.empty()) {
    return;
  }
  if (joined_ && room_.id == room_id) {
    return;
  }
  if (joined_) {
    Leave();
  }
  if (room_.id != room_id) {
    room_.name = room_id;
  }
  room_.id = room_id;
  joined_ = false;
  if (signaling_ && signaling_->state() == SignalingClient::State::kReady) {
    SendJoin();
  }
}

void RoomManager::Leave() {
  if (signaling_ && joined_ &&
      signaling_->state() == SignalingClient::State::kReady) {
    base::Value::Dict data;
    data.Set("room_id", room_.id);
    signaling_->SendMessage("room.leave", std::move(data));
  }
  joined_ = false;
  NotifyLeft();
}

void RoomManager::AddObserver(Observer* observer) {
  if (observer &&
      std::find(observers_.begin(), observers_.end(), observer) ==
          observers_.end()) {
    observers_.push_back(observer);
  }
}

void RoomManager::RemoveObserver(Observer* observer) {
  observers_.erase(std::remove(observers_.begin(), observers_.end(), observer),
                   observers_.end());
}

void RoomManager::OnSignalingMessage(const std::string& type,
                                     const base::Value::Dict& data) {
  if (type == "room.joined") {
    if (const std::string* room_id = data.FindString("room_id")) {
      room_.id = *room_id;
    }
    if (const std::string* room_name = data.FindString("room_name")) {
      room_.name = *room_name;
    } else if (room_.name.empty()) {
      room_.name = room_.id;
    }
    joined_ = true;
    NotifyJoined();
  } else if (type == "room.left") {
    joined_ = false;
    NotifyLeft();
  }
}

void RoomManager::OnSignalingStateChanged(SignalingClient::State state) {
  if (state == SignalingClient::State::kReady) {
    if (!joined_ && !room_.id.empty()) {
      SendJoin();
    }
  } else if (state == SignalingClient::State::kDisconnected) {
    joined_ = false;
  }
}

void RoomManager::SendJoin() {
  if (!signaling_ || room_.id.empty()) {
    return;
  }
  base::Value::Dict data;
  data.Set("room_id", room_.id);
  signaling_->SendMessage("room.join", std::move(data));
}

void RoomManager::NotifyJoined() {
  base::Value::Dict payload;
  payload.Set("joined", true);
  payload.Set("room_id", room_.id);
  payload.Set("room_name", room_.name);
  dispatcher_->Dispatch("room.state", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnRoomJoined(room_);
  }
}

void RoomManager::NotifyLeft() {
  base::Value::Dict payload;
  payload.Set("joined", false);
  payload.Set("room_id", room_.id);
  dispatcher_->Dispatch("room.state", WriteJson(payload));
  for (raw_ptr<Observer> observer : observers_) {
    observer->OnRoomLeft();
  }
}

}  // namespace velo
