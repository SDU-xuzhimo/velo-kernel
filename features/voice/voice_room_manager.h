// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_VOICE_ROOM_MANAGER_H_
#define VELO_FEATURES_VOICE_VOICE_ROOM_MANAGER_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/core/services/voice/voice_controller.h"
#include "velo/features/room/room_manager.h"
#include "velo/features/voice/voice_session.h"

namespace velo {

class AudioDeviceFactory;
class AudioEngine;

// Application-level owner of the current voice session and the shared WebRTC
// audio engine. UI/JNI calls this on the main task runner.
class VoiceRoomManager : public VoiceController,
                         public SignalingClient::Observer,
                         public RoomManager::Observer {
 public:
  VoiceRoomManager(SignalingClient* signaling,
                   EventDispatcher* dispatcher,
                   scoped_refptr<base::SequencedTaskRunner> main_task_runner,
                   AudioDeviceFactory* audio_device_factory,
                   RoomManager* room_manager);
  VoiceRoomManager(const VoiceRoomManager&) = delete;
  VoiceRoomManager& operator=(const VoiceRoomManager&) = delete;
  ~VoiceRoomManager() override;

  bool Join(const std::string& channel_id) override;
  void Leave() override;
  void SetMuted(bool muted) override;
  void SetDeafened(bool deafened) override;
  void SetInputVolume(double volume) override;
  void SetOutputVolume(double volume) override;
  void SetAudioInterrupted(bool interrupted) override;
  void SetParticipantVolume(const std::string& user_id, double volume) override;
  void ServerMute(const std::string& target_user_id, bool muted) override;

  // SignalingClient::Handler:
  void OnSignalingMessage(const std::string& type,
                          const base::Value::Dict& data) override;

  // SignalingClient::Observer:
  void OnSignalingStateChanged(SignalingClient::State state) override;

  // RoomManager::Observer:
  void OnRoomJoined(const Room& room) override;
  void OnRoomLeft() override;

  std::string GetStateJson() const override;
  bool has_session() const { return session_ != nullptr; }

  void Shutdown();

 private:
  void DispatchError(const std::string& code, const std::string& message);
  bool StartSession(const std::string& channel_id);
  void OnAudioEngineInitialized(const std::string& channel_id, bool success);

  raw_ptr<SignalingClient> signaling_;
  raw_ptr<EventDispatcher> dispatcher_;
  scoped_refptr<base::SequencedTaskRunner> main_task_runner_;
  raw_ptr<AudioDeviceFactory> audio_device_factory_;
  raw_ptr<RoomManager> room_manager_;
  scoped_refptr<AudioEngine> audio_engine_;
  scoped_refptr<VoiceSession> session_;
  scoped_refptr<base::SequencedTaskRunner> voice_task_runner_;
  bool initializing_ = false;
  std::string pending_channel_id_;
  std::string desired_channel_id_;
  bool resume_after_room_join_ = false;
  double input_volume_ = 1.0;
  double output_volume_ = 1.0;
  base::WeakPtrFactory<VoiceRoomManager> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_VOICE_ROOM_MANAGER_H_
