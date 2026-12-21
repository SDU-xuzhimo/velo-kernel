// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_VOICE_TYPES_H_
#define VELO_FEATURES_VOICE_VOICE_TYPES_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/values.h"

namespace velo {

enum class VoiceConnectionState {
  kIdle,
  kJoining,
  kConnected,
  kReconnectingSignaling,
  kReconnectingMedia,
  kError,
  kLeft,
};

std::string VoiceConnectionStateToString(VoiceConnectionState state);

struct VoiceParticipant {
  VoiceParticipant();
  VoiceParticipant(const VoiceParticipant&);
  VoiceParticipant& operator=(const VoiceParticipant&);
  ~VoiceParticipant();

  std::string voice_session_id;
  std::string user_id;
  std::string display_name;
  std::string avatar_file_id;
  bool self_muted = false;
  bool server_muted = false;
  bool deafened = false;
  bool speaking = false;
  std::string connection_state = "connected";
  int64_t joined_at_ms = 0;
};

base::Value::Dict VoiceParticipantToValue(const VoiceParticipant& participant);
bool VoiceParticipantFromValue(const base::Value::Dict& value,
                               VoiceParticipant* participant);

struct VoiceState {
  VoiceState();
  VoiceState(const VoiceState&);
  VoiceState& operator=(const VoiceState&);
  ~VoiceState();

  VoiceConnectionState connection_state = VoiceConnectionState::kIdle;
  std::string channel_id;
  std::string voice_session_id;
  std::string self_user_id;
  bool self_can_manage = false;
  std::string error_code;
  std::string error_message;
  std::vector<VoiceParticipant> participants;
};

base::Value::Dict VoiceStateToValue(const VoiceState& state);

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_VOICE_TYPES_H_
