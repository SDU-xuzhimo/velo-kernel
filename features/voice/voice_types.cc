// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/voice_types.h"

namespace velo {

VoiceParticipant::VoiceParticipant() = default;
VoiceParticipant::VoiceParticipant(const VoiceParticipant&) = default;
VoiceParticipant& VoiceParticipant::operator=(const VoiceParticipant&) =
    default;
VoiceParticipant::~VoiceParticipant() = default;

VoiceState::VoiceState() = default;
VoiceState::VoiceState(const VoiceState&) = default;
VoiceState& VoiceState::operator=(const VoiceState&) = default;
VoiceState::~VoiceState() = default;

namespace {

std::string GetString(const base::Value::Dict& value, const char* key) {
  const std::string* text = value.FindString(key);
  return text ? *text : std::string();
}

bool GetBool(const base::Value::Dict& value, const char* key) {
  return value.FindBool(key).value_or(false);
}

int64_t GetInt64(const base::Value::Dict& value, const char* key) {
  return value.FindDouble(key).value_or(0);
}

}  // namespace

std::string VoiceConnectionStateToString(VoiceConnectionState state) {
  switch (state) {
    case VoiceConnectionState::kIdle:
      return "idle";
    case VoiceConnectionState::kJoining:
      return "joining";
    case VoiceConnectionState::kConnected:
      return "connected";
    case VoiceConnectionState::kReconnectingSignaling:
      return "reconnecting_signaling";
    case VoiceConnectionState::kReconnectingMedia:
      return "reconnecting_media";
    case VoiceConnectionState::kError:
      return "error";
    case VoiceConnectionState::kLeft:
      return "left";
  }
  return "idle";
}

base::Value::Dict VoiceParticipantToValue(const VoiceParticipant& participant) {
  base::Value::Dict value;
  value.Set("voice_session_id", participant.voice_session_id);
  value.Set("user_id", participant.user_id);
  value.Set("display_name", participant.display_name);
  value.Set("avatar_file_id", participant.avatar_file_id);
  value.Set("self_muted", participant.self_muted);
  value.Set("server_muted", participant.server_muted);
  value.Set("deafened", participant.deafened);
  value.Set("speaking", participant.speaking);
  value.Set("connection_state", participant.connection_state);
  value.Set("joined_at_ms", static_cast<double>(participant.joined_at_ms));
  return value;
}

bool VoiceParticipantFromValue(const base::Value::Dict& value,
                               VoiceParticipant* participant) {
  if (!participant) {
    return false;
  }
  participant->voice_session_id = GetString(value, "voice_session_id");
  participant->user_id = GetString(value, "user_id");
  participant->display_name = GetString(value, "display_name");
  participant->avatar_file_id = GetString(value, "avatar_file_id");
  participant->self_muted = GetBool(value, "self_muted");
  participant->server_muted = GetBool(value, "server_muted");
  participant->deafened = GetBool(value, "deafened");
  participant->speaking = GetBool(value, "speaking");
  const std::string connection_state = GetString(value, "connection_state");
  participant->connection_state =
      connection_state.empty() ? "connected" : connection_state;
  participant->joined_at_ms = GetInt64(value, "joined_at_ms");
  return !participant->voice_session_id.empty();
}

base::Value::Dict VoiceStateToValue(const VoiceState& state) {
  base::Value::Dict value;
  value.Set("state", VoiceConnectionStateToString(state.connection_state));
  value.Set("channel_id", state.channel_id);
  value.Set("voice_session_id", state.voice_session_id);
  value.Set("self_user_id", state.self_user_id);
  value.Set("self_can_manage", state.self_can_manage);
  value.Set("error_code", state.error_code);
  value.Set("error_message", state.error_message);
  base::Value::List participants;
  for (const VoiceParticipant& participant : state.participants) {
    participants.Append(VoiceParticipantToValue(participant));
  }
  value.Set("participants", std::move(participants));
  return value;
}

}  // namespace velo
