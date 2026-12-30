// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/voice_room_manager.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "velo/features/voice/audio_engine.h"

namespace velo {

VoiceRoomManager::VoiceRoomManager(
    SignalingClient* signaling,
    EventDispatcher* dispatcher,
    scoped_refptr<base::SequencedTaskRunner> main_task_runner,
    AudioDeviceFactory* audio_device_factory,
    RoomManager* room_manager)
    : signaling_(signaling),
      dispatcher_(dispatcher),
      main_task_runner_(std::move(main_task_runner)),
      audio_device_factory_(audio_device_factory),
      room_manager_(room_manager),
      voice_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::WithBaseSyncPrimitives(),
           base::TaskPriority::USER_VISIBLE})) {
  if (signaling_) {
    signaling_->AddObserver(this);
  }
  if (room_manager_) {
    room_manager_->AddObserver(this);
  }
}

VoiceRoomManager::~VoiceRoomManager() {
  if (room_manager_) {
    room_manager_->RemoveObserver(this);
  }
  if (signaling_) {
    signaling_->RemoveObserver(this);
  }
  Shutdown();
}

bool VoiceRoomManager::Join(const std::string& channel_id) {
  if (channel_id.empty()) {
    return false;
  }
  if (!audio_device_factory_) {
    DispatchError("audio_unavailable",
                  "No platform audio device factory is available");
    return false;
  }
  desired_channel_id_ = channel_id;
  resume_after_room_join_ = false;
  if (session_ &&
      (session_->state().connection_state == VoiceConnectionState::kJoining ||
       session_->state().connection_state ==
           VoiceConnectionState::kConnected)) {
    if (session_->state().channel_id == channel_id) {
      return true;
    }
    session_->Leave();
    session_.reset();
  }

  if (!audio_engine_) {
    audio_engine_ = base::MakeRefCounted<AudioEngine>(audio_device_factory_);
  }
  if (audio_engine_->initialized()) {
    return StartSession(channel_id);
  }
  if (initializing_) {
    pending_channel_id_ = channel_id;
    return true;
  }

  initializing_ = true;
  pending_channel_id_ = channel_id;
  scoped_refptr<AudioEngine> engine = audio_engine_;
  base::WeakPtr<VoiceRoomManager> weak = weak_factory_.GetWeakPtr();
  voice_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](scoped_refptr<AudioEngine> engine) {
            return engine->Initialize();
          },
          engine),
      base::BindOnce(&VoiceRoomManager::OnAudioEngineInitialized, weak,
                     channel_id));
  return true;
}

bool VoiceRoomManager::StartSession(const std::string& channel_id) {
  session_ = base::MakeRefCounted<VoiceSession>(
      audio_engine_.get(), signaling_, dispatcher_, main_task_runner_);
  session_->SetOutputVolume(output_volume_);
  session_->Join(channel_id);
  return true;
}

void VoiceRoomManager::OnAudioEngineInitialized(const std::string& channel_id,
                                                bool success) {
  initializing_ = false;
  if (!success) {
    pending_channel_id_.clear();
    desired_channel_id_.clear();
    if (audio_engine_) {
      scoped_refptr<AudioEngine> engine = audio_engine_;
      audio_engine_.reset();
      voice_task_runner_->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](scoped_refptr<AudioEngine> engine) {
                engine->Shutdown();
              },
              engine));
    }
    DispatchError("audio_init_failed",
                  "Failed to initialize the audio device");
    return;
  }
  if (!audio_engine_ || pending_channel_id_.empty()) {
    // A Leave() during initialization cancels the deferred join.
    return;
  }
  audio_engine_->SetLocalAudioVolume(input_volume_);
  const std::string target = pending_channel_id_;
  pending_channel_id_.clear();
  StartSession(target);
}

void VoiceRoomManager::Leave() {
  pending_channel_id_.clear();
  desired_channel_id_.clear();
  resume_after_room_join_ = false;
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

void VoiceRoomManager::SetInputVolume(double volume) {
  input_volume_ = std::clamp(volume, 0.0, 1.0);
  if (audio_engine_) {
    audio_engine_->SetLocalAudioVolume(input_volume_);
  }
}

void VoiceRoomManager::SetOutputVolume(double volume) {
  output_volume_ = std::clamp(volume, 0.0, 1.0);
  if (session_) {
    session_->SetOutputVolume(output_volume_);
  }
}

void VoiceRoomManager::SetAudioInterrupted(bool interrupted) {
  if (session_) {
    session_->SetAudioInterrupted(interrupted);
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

void VoiceRoomManager::OnSignalingStateChanged(SignalingClient::State state) {
  if (state == SignalingClient::State::kReady) {
    // A media-recovery join may have failed to send while signaling was down.
    // Retry it after room membership is restored.
    if (session_ && !desired_channel_id_.empty() &&
        session_->IsReconnecting()) {
      resume_after_room_join_ = true;
    }
    return;
  }
  if (!session_ || desired_channel_id_.empty()) {
    return;
  }
  const VoiceConnectionState voice_state = session_->state().connection_state;
  if (voice_state == VoiceConnectionState::kConnected ||
      voice_state == VoiceConnectionState::kJoining ||
      voice_state == VoiceConnectionState::kReconnectingSignaling ||
      voice_state == VoiceConnectionState::kReconnectingMedia) {
    resume_after_room_join_ = true;
    if (voice_state != VoiceConnectionState::kReconnectingSignaling) {
      session_->OnSignalingDisconnected();
    }
  }
}

void VoiceRoomManager::OnRoomJoined(const Room& /*room*/) {
  if (!signaling_ || signaling_->state() != SignalingClient::State::kReady) {
    return;
  }
  if (!session_ || desired_channel_id_.empty()) {
    return;
  }
  if (resume_after_room_join_) {
    resume_after_room_join_ = false;
    session_->Resume();
    return;
  }
  if (session_->state().connection_state == VoiceConnectionState::kJoining) {
    // Retry an initial join that was requested before the signaling socket
    // and room membership were ready.
    session_->Join(desired_channel_id_);
  }
}

void VoiceRoomManager::OnRoomLeft() {
  // RoomManager emits OnRoomLeft when signaling disconnects as well; do not
  // treat that as an explicit voice leave. Voice reconnect is driven by
  // desired_channel_id_ and OnSignalingStateChanged/OnRoomJoined.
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
  pending_channel_id_.clear();
  desired_channel_id_.clear();
  resume_after_room_join_ = false;
  if (session_) {
    session_->Leave();
    session_ = nullptr;
  }
  if (audio_engine_) {
    scoped_refptr<AudioEngine> engine = audio_engine_;
    audio_engine_.reset();
    voice_task_runner_->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](scoped_refptr<AudioEngine> engine) {
              engine->Shutdown();
            },
            engine));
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
