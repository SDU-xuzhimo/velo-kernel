// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_VOICE_VOICE_CONTROLLER_H_
#define VELO_CORE_SERVICES_VOICE_VOICE_CONTROLLER_H_

#include <memory>
#include <string>

#include "velo/core/services/signaling/signaling_client.h"

namespace velo {

class EventDispatcher;
class RoomManager;

// Platform-injectable voice control surface. WebRTC/mediasoup specifics stay
// in features/voice and the platform runtime factory.
class VoiceController : public SignalingClient::Handler {
 public:
  ~VoiceController() override = default;

  virtual bool Join(const std::string& channel_id) = 0;
  virtual void Leave() = 0;
  virtual void SetMuted(bool muted) = 0;
  virtual void SetDeafened(bool deafened) = 0;
  virtual void SetInputVolume(double volume) = 0;
  virtual void SetOutputVolume(double volume) = 0;
  virtual void SetAudioInterrupted(bool interrupted) = 0;
  virtual void SetParticipantVolume(const std::string& user_id,
                                    double volume) = 0;
  virtual void ServerMute(const std::string& target_user_id, bool muted) = 0;
  virtual std::string GetStateJson() const = 0;
};

// Factory used by VeloRuntime to create a voice controller after signaling and
// room state exist. Returning null disables voice for the platform.
class VoiceModuleFactory {
 public:
  virtual ~VoiceModuleFactory() = default;

  virtual std::unique_ptr<VoiceController> Create(
      SignalingClient* signaling,
      EventDispatcher* dispatcher,
      RoomManager* room_manager) = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_VOICE_VOICE_CONTROLLER_H_
