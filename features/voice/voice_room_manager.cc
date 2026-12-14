// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/voice_room_manager.h"

#include <optional>
#include <utility>

#include "base/json/json_writer.h"
#include "base/logging.h"
#include "velo/features/voice/audio_engine.h"

namespace velo {

VoiceRoomManager::VoiceRoomManager(
    SignalingClient* signaling,
    EventDispatcher* dispatcher,
    scoped_refptr<base::SequencedTaskRunner> main_task_runner,
    AudioDeviceFactory* audio_device_factory)
    : signaling_(signaling),
      dispatcher_(dispatcher),
      main_task_runner_(std::move(main_task_runner)),
      audio_device_factory_(audio_device_factory) {}

VoiceRoomManager::~VoiceRoomManager() {
  Shutdown();
}

bool VoiceRoomManager::Join(const std::string& channel_id) {
  if (channel_id.empty()) {
    return false;
  }
  if (session_ &&
      (session_->state().connection_state == VoiceConnectionState::kJoining ||
       session_->state().connection_state ==
           VoiceConnectionState::kConnected)) {
    if (session_->state().channel_id == channel_id) {
      return true;
    }
    session_->Leave();
  }

  if (!audio_device_factory_) {
    DispatchError("audio_unavailable",
                  "No platform audio device factory is available");
    return false;
  }
  if (!audio_engine_) {
    audio_engine_ = std::make_unique<AudioEngine>(audio_device_factory_);
  }
  if (!audio_engine_->Initialize()) {
    DispatchError("audio_init_failed",
                  "Failed to initialize the audio device");
    return false;
  }

  session_ = base::MakeRefCounted<VoiceSession>(
      audio_engine_.get(), signaling_, dispatcher_, main_task_runner_);
  session_->Join(channel_id);
  return true;
}

void VoiceRoomManager::Leave() {
  if (!session_) {
    return;
  }
  session_->Leave();
  session_ = nullptr;
}

void VoiceRoomManager::SetMuted(bool muted) {
  if (session_) {
    session_->SetMuted(muted);
  }
}

void VoiceRoomManager::SetDeafened(bool deafened) {
  if (session_) {
    session_->SetDeafened(deafened);
  }
}

void VoiceRoomManager::SetParticipantVolume(const std::string& user_id,
                                            double volume) {
  if (session_) {
    session_->SetParticipantVolume(user_id, volume);
  }
}

void VoiceRoomManager::ServerMute(const std::string& target_user_id,
                                  bool muted) {
  if (session_) {
    session_->ServerMute(target_user_id, muted);
  }
}

void VoiceRoomManager::OnSignalingMessage(const std::string& type,
                                          const base::Value::Dict& data) {
  if (session_) {
    session_->HandleSignalingMessage(type, data);
  }
}

std::string VoiceRoomManager::GetStateJson() const {
  if (session_) {
    return session_->GetStateJson();
  }
  VoiceState idle;
  std::optional<std::string> json = base::WriteJson(VoiceStateToValue(idle));
  return json ? *json : std::string("{}");
}

void VoiceRoomManager::Shutdown() {
  if (session_) {
    session_->Leave();
    session_ = nullptr;
  }
  if (audio_engine_) {
    audio_engine_->Shutdown();
    audio_engine_.reset();
  }
}

void VoiceRoomManager::DispatchError(const std::string& code,
                                     const std::string& message) {
  LOG(ERROR) << "voice: " << code << ": " << message;
  if (!dispatcher_) {
    return;
  }
  VoiceState state;
  state.connection_state = VoiceConnectionState::kError;
  state.error_code = code;
  state.error_message = message;
  std::optional<std::string> json = base::WriteJson(VoiceStateToValue(state));
  if (json) {
    dispatcher_->Dispatch("voice.state", *json);
  }
}

}  // namespace velo
