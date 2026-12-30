// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/voice_session.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/rand_util.h"
#include "base/synchronization/waitable_event.h"
#include "velo/features/voice/audio_engine.h"
#include "velo/features/voice/voice_json.h"

namespace velo {

namespace {

std::string GetString(const base::Value::Dict& value, const char* key) {
  const std::string* text = value.FindString(key);
  return text ? *text : std::string();
}

base::Value::Dict JsonToDictOrEmpty(const nlohmann::json& json) {
  base::Value::Dict dict;
  JsonToDict(json, &dict);
  return dict;
}

nlohmann::json DictToJson(const base::Value::Dict* dict) {
  return dict ? ValueToJson(base::Value(dict->Clone())) : nlohmann::json();
}

std::string StateToJson(const VoiceState& state) {
  std::optional<std::string> json =
      base::WriteJson(VoiceStateToValue(state));
  return json ? *json : std::string("{}");
}

bool IsTerminalVoiceError(const std::string& code) {
  return code == "permission_denied" || code == "invalid_channel" ||
         code == "invalid_channel_kind" || code == "channel_full" ||
         code == "invalid_request" || code == "already_in_voice" ||
         code == "audio_init_failed" || code == "media_init_failed" ||
         code == "invalid_capabilities" || code == "server_muted" ||
         code == "invalid_kind" || code == "invalid_source_type" ||
         code == "voice_session_invalid";
}

}  // namespace

void VoiceSessionDeletionTraits::Destruct(const VoiceSession* session) {
  if (!session) {
    return;
  }
  if (!session->main_task_runner_ ||
      session->main_task_runner_->RunsTasksInCurrentSequence()) {
    delete session;
    return;
  }
  session->main_task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(&VoiceSessionDeletionTraits::DeleteOnMain,
                     base::Unretained(session)));
}

void VoiceSessionDeletionTraits::DeleteOnMain(const VoiceSession* session) {
  delete session;
}

VoiceSession::VoiceSession(
    AudioEngine* audio_engine,
    SignalingClient* signaling,
    EventDispatcher* dispatcher,
    scoped_refptr<base::SequencedTaskRunner> main_task_runner)
    : audio_engine_(audio_engine),
      signaling_(signaling),
      dispatcher_(dispatcher),
      main_task_runner_(std::move(main_task_runner)) {}

VoiceSession::~VoiceSession() = default;

void VoiceSession::Join(const std::string& channel_id) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::Join,
                              base::WrapRefCounted(this), channel_id));
    return;
  }
  if (channel_id.empty()) {
    return;
  }
  if (state_.connection_state == VoiceConnectionState::kJoining &&
      !join_sent_ && state_.channel_id == channel_id) {
    // The initial join was attempted before signaling/room membership was
    // ready; retry it now that the room is available.
    BeginFreshJoin(channel_id);
    return;
  }
  if (state_.connection_state == VoiceConnectionState::kJoining ||
      state_.connection_state == VoiceConnectionState::kConnected ||
      state_.connection_state ==
          VoiceConnectionState::kReconnectingSignaling ||
      state_.connection_state ==
          VoiceConnectionState::kReconnectingMedia) {
    return;
  }
  BeginFreshJoin(channel_id);
}

void VoiceSession::BeginFreshJoin(const std::string& channel_id,
                                  VoiceConnectionState initial_state) {
  const std::string target = channel_id;
  if (target.empty()) {
    return;
  }
  media_disconnect_timer_.Stop();
  retry_timer_.Stop();
  stats_timer_.Stop();
  closed_ = false;
  resume_pending_ = false;
  resume_request_id_.clear();
  reconnecting_ = initial_state != VoiceConnectionState::kJoining;
  const bool is_reconnect = reconnecting_.load();
  if (is_reconnect) {
    if (recovery_started_at_.is_null()) {
      recovery_started_at_ = base::TimeTicks::Now();
    }
  } else {
    retry_attempt_ = 0;
    join_request_id_.clear();
    join_started_at_ = base::TimeTicks::Now();
    recovery_started_at_ = base::TimeTicks();
  }
  has_media_ = false;
  self_voice_session_id_.clear();
  std::vector<VoiceParticipant> previous_participants =
      std::move(state_.participants);
  state_ = VoiceState();
  state_.channel_id = target;
  state_.connection_state = initial_state;
  state_.participants = std::move(previous_participants);
  DispatchState();
  // Close any previous media on the signaling thread before handling the new
  // voice.joined response (PostToSignaling is ordered).
  CloseMedia(false);

  join_request_id_ = "join-" + std::to_string(next_request_id_++);
  base::Value::Dict data;
  data.Set("channel_id", target);
  data.Set("request_id", join_request_id_);
  const bool sent = SendSignal("voice.join", std::move(data));
  join_sent_ = sent;
  LOG(INFO) << "voice: join requested channel=" << target
            << " sent=" << sent
            << (is_reconnect ? " reconnect=1" : " reconnect=0");
}

void VoiceSession::OnSignalingDisconnected() {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::OnSignalingDisconnected,
                              base::WrapRefCounted(this)));
    return;
  }
  if (state_.channel_id.empty() || closed_ ||
      state_.connection_state == VoiceConnectionState::kLeft ||
      state_.connection_state == VoiceConnectionState::kError) {
    return;
  }
  const VoiceConnectionState previous_state = state_.connection_state;
  retry_timer_.Stop();
  resume_pending_ = true;
  reconnecting_ = true;
  if (recovery_started_at_.is_null()) {
    recovery_started_at_ = base::TimeTicks::Now();
  }
  if (state_.connection_state != VoiceConnectionState::kReconnectingMedia) {
    state_.connection_state = VoiceConnectionState::kReconnectingSignaling;
  }
  if (previous_state != VoiceConnectionState::kReconnectingSignaling &&
      previous_state != VoiceConnectionState::kReconnectingMedia) {
    LOG(INFO) << "voice: voice_event=voice_reconnect_started"
              << " channel=" << state_.channel_id
              << " session=" << state_.voice_session_id
              << " domain=signaling";
  }
  DispatchState();
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session) {
        if (session->media_) {
          session->media_->CancelPending("signaling_unavailable");
        }
      },
      base::WrapRefCounted(this)));
}

void VoiceSession::Resume() {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(
        base::BindOnce(&VoiceSession::Resume, base::WrapRefCounted(this)));
    return;
  }
  if (state_.channel_id.empty() || closed_ ||
      state_.connection_state == VoiceConnectionState::kLeft ||
      state_.connection_state == VoiceConnectionState::kError) {
    return;
  }
  if (self_voice_session_id_.empty()) {
    BeginFreshJoin(state_.channel_id,
                   VoiceConnectionState::kReconnectingSignaling);
    return;
  }
  resume_pending_ = true;
  reconnecting_ = true;
  resume_request_id_ = "resume-" + std::to_string(next_request_id_++);
  state_.connection_state = VoiceConnectionState::kReconnectingSignaling;
  DispatchState();
  base::Value::Dict data;
  data.Set("channel_id", state_.channel_id);
  data.Set("voice_session_id", self_voice_session_id_);
  data.Set("request_id", resume_request_id_);
  const bool sent = SendSignal("voice.resume", std::move(data));
  LOG(INFO) << "voice: resume requested channel=" << state_.channel_id
            << " session=" << self_voice_session_id_ << " sent=" << sent;
}

void VoiceSession::Leave() {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::Leave,
                              base::WrapRefCounted(this)));
    return;
  }
  if (state_.channel_id.empty()) {
    return;
  }
  media_disconnect_timer_.Stop();
  retry_timer_.Stop();
  stats_timer_.Stop();
  retry_attempt_ = 0;
  resume_pending_ = false;
  resume_request_id_.clear();
  reconnecting_ = false;
  base::Value::Dict data;
  data.Set("channel_id", state_.channel_id);
  data.Set("request_id", "leave-" + std::to_string(next_request_id_++));
  SendSignal("voice.leave", std::move(data));
  join_sent_ = false;
  state_.connection_state = VoiceConnectionState::kLeft;
  state_.participants.clear();
  DispatchState();
  CloseMedia(false);
  closed_ = true;
}

void VoiceSession::SetOutputVolume(double volume) {
  const double clamped = std::clamp(volume, 0.0, 1.0);
  output_volume_.store(clamped, std::memory_order_relaxed);
  PostToSignaling(base::BindOnce(&VoiceSession::ApplyAllVolumesOnSignaling,
                                 base::WrapRefCounted(this)));
}

void VoiceSession::SetMuted(bool muted) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::SetMuted,
                              base::WrapRefCounted(this), muted));
    return;
  }
  self_muted_ = muted;
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, bool muted) {
        if (session->audio_engine_) {
          session->audio_engine_->SetLocalAudioEnabled(
              !muted && !session->server_muted_.load() &&
              !session->audio_interrupted_.load());
        }
      },
      base::WrapRefCounted(this), muted));
  base::Value::Dict data;
  data.Set("channel_id", state_.channel_id);
  data.Set("muted", muted);
  data.Set("request_id", "mute-" + std::to_string(next_request_id_++));
  SendSignal("voice.mute", std::move(data));
  for (VoiceParticipant& participant : state_.participants) {
    if (participant.voice_session_id == self_voice_session_id_) {
      participant.self_muted = muted;
    }
  }
  DispatchState();
}

void VoiceSession::SetDeafened(bool deafened) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::SetDeafened,
                              base::WrapRefCounted(this), deafened));
    return;
  }
  deafened_ = deafened;
  LOG(INFO) << "voice: deafened=" << deafened;
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, bool deafened) {
        session->deafened_on_signaling_ = deafened;
        session->ApplyAllVolumesOnSignaling();
      },
      base::WrapRefCounted(this), deafened));
  base::Value::Dict data;
  data.Set("channel_id", state_.channel_id);
  data.Set("deafened", deafened);
  data.Set("request_id", "deafen-" + std::to_string(next_request_id_++));
  SendSignal("voice.deafen", std::move(data));
  for (VoiceParticipant& participant : state_.participants) {
    if (participant.voice_session_id == self_voice_session_id_) {
      participant.deafened = deafened;
    }
  }
  DispatchState();
}

void VoiceSession::SetAudioInterrupted(bool interrupted) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::SetAudioInterrupted,
                              base::WrapRefCounted(this), interrupted));
    return;
  }
  if (audio_interrupted_.exchange(interrupted) == interrupted) {
    return;
  }
  LOG(INFO) << "voice: audio_interrupted=" << (interrupted ? 1 : 0);
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, bool interrupted) {
        session->audio_interrupted_on_signaling_ = interrupted;
        if (session->audio_engine_) {
          session->audio_engine_->SetLocalAudioEnabled(
              !interrupted && !session->self_muted_.load() &&
              !session->server_muted_.load());
        }
        session->ApplyAllVolumesOnSignaling();
      },
      base::WrapRefCounted(this), interrupted));
}

void VoiceSession::SetParticipantVolume(const std::string& user_id,
                                        double volume) {
  if (user_id.empty()) {
    return;
  }
  const double clamped = std::clamp(volume, 0.0, 1.0);
  {
    base::AutoLock lock(volume_lock_);
    user_volumes_[user_id] = clamped;
  }
  PostToSignaling(base::BindOnce(&VoiceSession::ApplyVolumeOnSignaling,
                                 base::WrapRefCounted(this), user_id,
                                 clamped));
}

void VoiceSession::ServerMute(const std::string& target_user_id, bool muted) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::ServerMute,
                              base::WrapRefCounted(this), target_user_id,
                              muted));
    return;
  }
  base::Value::Dict data;
  data.Set("channel_id", state_.channel_id);
  data.Set("target_user_id", target_user_id);
  data.Set("muted", muted);
  data.Set("request_id", "server-mute-" + std::to_string(next_request_id_++));
  SendSignal("voice.server-mute", std::move(data));
}

void VoiceSession::HandleSignalingMessage(const std::string& type,
                                          const base::Value::Dict& data) {
  if (type == "voice.joined") {
    HandleJoined(data);
  } else if (type == "voice.resumed") {
    HandleResumed(data);
  } else if (type == "voice.transport-created") {
    HandleTransportCreated(data);
  } else if (type == "voice.transport-connected") {
    HandleTransportConnected(data);
  } else if (type == "voice.produced") {
    HandleProduced(data);
  } else if (type == "voice.consumed") {
    HandleConsumed(data);
  } else if (type == "voice.consumer-resumed") {
    HandleConsumerResumed(data);
  } else if (type == "voice.new-producer") {
    HandleNewProducer(data);
  } else if (type == "voice.state") {
    HandleState(data);
  } else if (type == "voice.peer-left") {
    HandlePeerLeft(data);
  } else if (type == "voice.speaking-state") {
    HandleSpeaking(data);
  } else if (type == "voice.server-muted") {
    HandleServerMuted(data);
  } else if (type == "voice.left") {
    HandleLeft(data);
  } else if (type == "voice.error") {
    HandleError(data);
  }
}

std::string VoiceSession::GetStateJson() const {
  return StateToJson(state_);
}

void VoiceSession::OnConnectTransport(
    const std::string& transport_id,
    const std::string& dtls_parameters_json) {
  nlohmann::json parsed =
      nlohmann::json::parse(dtls_parameters_json, nullptr, false);
  if (parsed.is_discarded()) {
    if (media_) {
      media_->RejectConnect(transport_id, "invalid DTLS parameters");
    }
    return;
  }
  base::Value::Dict data;
  data.Set("transport_id", transport_id);
  data.Set("dtls_parameters", JsonToDictOrEmpty(parsed));
  data.Set("request_id", "connect-" + std::to_string(next_request_id_++));
  if (!SendSignal("voice.connect-transport", std::move(data)) && media_) {
    media_->RejectConnect(transport_id, "signaling is not ready");
  }
}

void VoiceSession::OnProduce(const std::string& request_id,
                             const std::string& transport_id,
                             const std::string& kind,
                             const std::string& rtp_parameters_json,
                             const std::string& app_data_json) {
  nlohmann::json rtp =
      nlohmann::json::parse(rtp_parameters_json, nullptr, false);
  nlohmann::json app_data =
      nlohmann::json::parse(app_data_json, nullptr, false);
  if (rtp.is_discarded()) {
    if (media_) {
      media_->RejectProduce(request_id, "invalid RTP parameters");
    }
    return;
  }
  base::Value::Dict data;
  data.Set("request_id", request_id);
  data.Set("transport_id", transport_id);
  data.Set("kind", kind);
  data.Set("source_type", "microphone");
  data.Set("rtp_parameters", JsonToDictOrEmpty(rtp));
  data.Set("app_data",
           JsonToDictOrEmpty(app_data.is_discarded() ? nlohmann::json::object()
                                                      : app_data));
  if (!SendSignal("voice.produce", std::move(data)) && media_) {
    media_->RejectProduce(request_id, "signaling is not ready");
  }
}

void VoiceSession::OnSessionError(const std::string& code,
                                  const std::string& message) {
  if (!has_media_.load() || reconnecting_.load()) {
    return;
  }
  if (code == "producer_closed") {
    StartMediaRecovery("producer_closed");
    return;
  }
  LOG(ERROR) << "voice: session_error code=" << code << " message=" << message;
  PostToMain(base::BindOnce(&VoiceSession::StartMediaRecovery,
                            base::WrapRefCounted(this),
                            "session_error:" + code));
}

void VoiceSession::OnTransportConnectionState(const std::string& state) {
  PostToMain(base::BindOnce(
      &VoiceSession::HandleTransportConnectionStateOnMain,
      base::WrapRefCounted(this), state));
}

void VoiceSession::HandleTransportConnectionStateOnMain(
    const std::string& state) {
  if (state_.connection_state != VoiceConnectionState::kConnected ||
      closed_) {
    return;
  }
  if (state == "connected") {
    media_disconnect_timer_.Stop();
    return;
  }
  if (state == "disconnected") {
    if (!media_disconnect_timer_.IsRunning()) {
      media_disconnect_timer_.Start(
          FROM_HERE, base::Seconds(4), this,
          &VoiceSession::OnMediaDisconnectTimeout);
    }
    return;
  }
  if (state == "failed" || state == "closed") {
    StartMediaRecovery("transport_" + state);
  }
}

void VoiceSession::OnMediaDisconnectTimeout() {
  if (state_.connection_state == VoiceConnectionState::kConnected &&
      !closed_) {
    StartMediaRecovery("transport_disconnected_timeout");
  }
}

void VoiceSession::StartMediaRecovery(const std::string& reason) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::StartMediaRecovery,
                              base::WrapRefCounted(this), reason));
    return;
  }
  if (state_.channel_id.empty() || closed_ ||
      state_.connection_state == VoiceConnectionState::kLeft ||
      state_.connection_state == VoiceConnectionState::kError ||
      state_.connection_state ==
          VoiceConnectionState::kReconnectingMedia) {
    return;
  }
  media_disconnect_timer_.Stop();
  if (recovery_started_at_.is_null()) {
    recovery_started_at_ = base::TimeTicks::Now();
  }
  LOG(INFO) << "voice: voice_event=voice_media_rebuild"
            << " channel=" << state_.channel_id
            << " session=" << state_.voice_session_id
            << " reason=" << reason;
  BeginFreshJoin(state_.channel_id,
                 VoiceConnectionState::kReconnectingMedia);
}

bool VoiceSession::SendSignal(const std::string& type,
                              base::Value::Dict data) {
  if (main_task_runner_->RunsTasksInCurrentSequence()) {
    return signaling_ && signaling_->SendMessage(type, std::move(data));
  }
  PostToMain(base::BindOnce(&VoiceSession::SendSignalOnMain,
                            base::WrapRefCounted(this), type,
                            std::move(data)));
  return true;
}

void VoiceSession::SendSignalOnMain(const std::string& type,
                                    base::Value::Dict data) {
  if (closed_ && type != "voice.leave") {
    return;
  }
  if (signaling_) {
    signaling_->SendMessage(type, std::move(data));
  }
}

void VoiceSession::DispatchEvent(const std::string& type,
                                 base::Value::Dict data) {
  if (main_task_runner_->RunsTasksInCurrentSequence()) {
    DispatchEventOnMain(type, std::move(data));
    return;
  }
  PostToMain(base::BindOnce(&VoiceSession::DispatchEventOnMain,
                            base::WrapRefCounted(this), type,
                            std::move(data)));
}

void VoiceSession::DispatchEventOnMain(const std::string& type,
                                       base::Value::Dict data) {
  if (!dispatcher_) {
    return;
  }
  std::optional<std::string> json = base::WriteJson(data);
  if (json) {
    dispatcher_->Dispatch(type, *json);
  }
}

void VoiceSession::DispatchState() {
  DispatchEvent("voice.state", VoiceStateToValue(state_));
}

void VoiceSession::PostToMain(base::OnceClosure task) {
  if (main_task_runner_) {
    main_task_runner_->PostTask(FROM_HERE, std::move(task));
  }
}

void VoiceSession::PostToSignaling(base::OnceClosure task) {
  if (!audio_engine_ || !audio_engine_->signaling_thread()) {
    return;
  }
  audio_engine_->signaling_thread()->PostTask(
      [task = std::move(task)]() mutable { std::move(task).Run(); });
}

bool VoiceSession::OnSignalingThread() const {
  return audio_engine_ && audio_engine_->signaling_thread() &&
         audio_engine_->signaling_thread()->IsCurrent();
}

void VoiceSession::StartStatsTimer() {
  if (!stats_timer_.IsRunning()) {
    stats_timer_.Start(FROM_HERE, base::Seconds(10), this,
                       &VoiceSession::OnStatsTimer);
  }
}

void VoiceSession::OnStatsTimer() {
  if (state_.connection_state != VoiceConnectionState::kConnected ||
      closed_ || state_.voice_session_id.empty()) {
    return;
  }
  const std::string session_id = state_.voice_session_id;
  PostToSignaling(base::BindOnce(&VoiceSession::LogStatsOnSignaling,
                                 base::WrapRefCounted(this), session_id));
}

void VoiceSession::LogStatsOnSignaling(const std::string& session_id) {
  if (!media_) {
    return;
  }
  nlohmann::json summary = media_->GetStatsSummary();
  summary["session"] = session_id;
  LOG(INFO) << "voice: voice_event=voice_stats " << summary.dump();
}

void VoiceSession::ScheduleReconnectRetry(const std::string& reason) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::ScheduleReconnectRetry,
                              base::WrapRefCounted(this), reason));
    return;
  }
  if (state_.channel_id.empty() || closed_ || !reconnecting_.load()) {
    return;
  }
  const int exponent = std::min(retry_attempt_, 5);
  int delay_ms = std::min(1000 * (1 << exponent), 30000);
  const int jitter_ms = delay_ms / 5;
  delay_ms += base::RandInt(-jitter_ms, jitter_ms);
  ++retry_attempt_;
  LOG(INFO) << "voice: voice_event=voice_retry_scheduled"
            << " channel=" << state_.channel_id
            << " session=" << state_.voice_session_id
            << " reason=" << reason
            << " attempt=" << retry_attempt_
            << " delay_ms=" << delay_ms;
  retry_timer_.Start(FROM_HERE, base::Milliseconds(delay_ms), this,
                     &VoiceSession::OnReconnectRetry);
}

void VoiceSession::OnReconnectRetry() {
  if (state_.channel_id.empty() || closed_ || !reconnecting_.load()) {
    return;
  }
  LOG(INFO) << "voice: voice_event=voice_retry_start"
            << " channel=" << state_.channel_id
            << " session=" << state_.voice_session_id
            << " attempt=" << retry_attempt_;
  const VoiceConnectionState target_state =
      state_.connection_state == VoiceConnectionState::kReconnectingSignaling
          ? VoiceConnectionState::kReconnectingSignaling
          : VoiceConnectionState::kReconnectingMedia;
  BeginFreshJoin(state_.channel_id, target_state);
}

void VoiceSession::HandleJoined(const base::Value::Dict& data) {
  if (state_.connection_state != VoiceConnectionState::kJoining &&
      state_.connection_state !=
          VoiceConnectionState::kReconnectingSignaling &&
      state_.connection_state !=
          VoiceConnectionState::kReconnectingMedia) {
    return;
  }
  const std::string response_request = GetString(data, "request_id");
  if (!join_request_id_.empty() && !response_request.empty() &&
      response_request != join_request_id_) {
    LOG(INFO) << "voice: ignoring stale voice.joined request="
              << response_request;
    return;
  }
  media_disconnect_timer_.Stop();
  retry_timer_.Stop();
  join_request_id_.clear();
  join_sent_ = false;
  resume_pending_ = false;
  resume_request_id_.clear();
  reconnecting_ = false;
  LOG(INFO) << "voice: joined session=" << GetString(data, "voice_session_id");
  self_voice_session_id_ = GetString(data, "voice_session_id");
  state_.voice_session_id = self_voice_session_id_;
  if (const base::Value::Dict* self = data.FindDict("self")) {
    self_user_id_ = GetString(*self, "user_id");
    state_.self_user_id = self_user_id_;
    state_.self_can_manage = self->FindBool("can_manage").value_or(false);
    server_muted_ = self->FindBool("server_muted").value_or(false);
  }

  state_.participants.clear();
  if (const base::Value::List* participants = data.FindList("participants")) {
    for (const base::Value& entry : *participants) {
      if (!entry.is_dict()) {
        continue;
      }
      VoiceParticipant participant;
      if (VoiceParticipantFromValue(entry.GetDict(), &participant)) {
        state_.participants.push_back(std::move(participant));
      }
    }
  }

  pending_producers_.clear();
  if (const base::Value::List* producers =
          data.FindList("existing_producers")) {
    for (const base::Value& entry : *producers) {
      if (!entry.is_dict()) {
        continue;
      }
      const base::Value::Dict& producer = entry.GetDict();
      ProducerDescriptor descriptor;
      descriptor.producer_id = GetString(producer, "producer_id");
      descriptor.user_id = GetString(producer, "user_id");
      if (!descriptor.producer_id.empty()) {
        pending_producers_.push_back(std::move(descriptor));
      }
    }
  }
  DispatchState();
  if (self_muted_.load()) {
    base::Value::Dict mute;
    mute.Set("channel_id", state_.channel_id);
    mute.Set("muted", true);
    mute.Set("request_id", "mute-" + std::to_string(next_request_id_++));
    SendSignal("voice.mute", std::move(mute));
  }
  if (deafened_) {
    base::Value::Dict deafen;
    deafen.Set("channel_id", state_.channel_id);
    deafen.Set("deafened", true);
    deafen.Set("request_id", "deafen-" + std::to_string(next_request_id_++));
    SendSignal("voice.deafen", std::move(deafen));
  }

  const base::Value::Dict* capabilities =
      data.FindDict("router_rtp_capabilities");
  if (!capabilities) {
    Fail("invalid_capabilities", "Missing router RTP capabilities");
    return;
  }
  nlohmann::json capabilities_json = DictToJson(capabilities);
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session,
         nlohmann::json capabilities_json) {
        session->media_ = std::make_unique<MediasoupSession>(
            session->audio_engine_.get(), session.get());
        session->has_media_ = true;
        session->consumed_producer_ids_.clear();
        if (!session->media_->Initialize(capabilities_json)) {
          session->Fail("media_init_failed",
                        "Failed to initialize mediasoup device");
          return;
        }
        if (!session->audio_engine_->StartLocalAudio()) {
          session->Fail("audio_init_failed", "Failed to start microphone");
          return;
        }
        session->audio_engine_->SetLocalAudioEnabled(
            !session->self_muted_.load() &&
            !session->server_muted_.load() &&
            !session->audio_interrupted_.load());
        base::Value::Dict send;
        send.Set("direction", "send");
        send.Set("request_id",
                 "transport-send-" + std::to_string(session->next_request_id_++));
        session->SendSignal("voice.create-transport", std::move(send));
        base::Value::Dict recv;
        recv.Set("direction", "recv");
        recv.Set("request_id",
                 "transport-recv-" + std::to_string(session->next_request_id_++));
        session->SendSignal("voice.create-transport", std::move(recv));
      },
      base::WrapRefCounted(this), std::move(capabilities_json)));
}

void VoiceSession::HandleResumed(const base::Value::Dict& data) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::HandleResumed,
                              base::WrapRefCounted(this), data.Clone()));
    return;
  }
  const std::string response_request = GetString(data, "request_id");
  if (!resume_request_id_.empty() && !response_request.empty() &&
      response_request != resume_request_id_) {
    LOG(INFO) << "voice: ignoring stale voice.resumed request="
              << response_request;
    return;
  }
  resume_pending_ = false;
  resume_request_id_.clear();
  const std::string resumed_session = GetString(data, "voice_session_id");
  const std::string media_state = GetString(data, "media_state");
  const int64_t elapsed_ms =
      recovery_started_at_.is_null()
          ? -1
          : (base::TimeTicks::Now() - recovery_started_at_).InMilliseconds();
  LOG(INFO) << "voice: resumed session=" << resumed_session
            << " media=" << media_state;
  if (media_state == "healthy" && has_media_.load()) {
    LOG(INFO) << "voice: voice_event=voice_resume_success"
              << " channel=" << state_.channel_id
              << " session=" << resumed_session
              << " media=" << media_state
              << " generation="
              << data.FindDouble("session_generation").value_or(0)
              << " elapsed_ms=" << elapsed_ms;
  }
  self_voice_session_id_ = resumed_session;
  state_.voice_session_id = self_voice_session_id_;
  if (const base::Value::Dict* self = data.FindDict("self")) {
    state_.self_user_id = GetString(*self, "user_id");
    self_user_id_ = state_.self_user_id;
    state_.self_can_manage = self->FindBool("can_manage").value_or(false);
    server_muted_ = self->FindBool("server_muted").value_or(false);
  }
  state_.participants.clear();
  if (const base::Value::List* participants = data.FindList("participants")) {
    for (const base::Value& entry : *participants) {
      if (!entry.is_dict()) {
        continue;
      }
      VoiceParticipant participant;
      if (VoiceParticipantFromValue(entry.GetDict(), &participant)) {
        state_.participants.push_back(std::move(participant));
      }
    }
  }

  if (media_state != "healthy" || !has_media_.load()) {
    BeginFreshJoin(state_.channel_id,
                   VoiceConnectionState::kReconnectingSignaling);
    return;
  }

  std::vector<ProducerDescriptor> existing_producers;
  if (const base::Value::List* producers =
          data.FindList("existing_producers")) {
    for (const base::Value& entry : *producers) {
      if (!entry.is_dict()) {
        continue;
      }
      const base::Value::Dict& producer = entry.GetDict();
      ProducerDescriptor descriptor;
      descriptor.producer_id = GetString(producer, "producer_id");
      descriptor.user_id = GetString(producer, "user_id");
      if (!descriptor.producer_id.empty()) {
        existing_producers.push_back(std::move(descriptor));
      }
    }
  }

  reconnecting_ = false;
  retry_attempt_ = 0;
  state_.connection_state = VoiceConnectionState::kConnected;
  recovery_started_at_ = base::TimeTicks();
  join_started_at_ = base::TimeTicks();
  StartStatsTimer();
  DispatchState();

  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session,
         std::vector<ProducerDescriptor> producers) {
        if (!session->media_) {
          return;
        }
        if (session->audio_engine_) {
          session->audio_engine_->SetLocalAudioEnabled(
              !session->self_muted_.load() &&
              !session->server_muted_.load() &&
              !session->audio_interrupted_.load());
        }
        const std::string self_producer =
            session->media_->producer_id();
        for (const ProducerDescriptor& producer : producers) {
          if (producer.producer_id == self_producer) {
            continue;
          }
          if (session->consumed_producer_ids_.count(producer.producer_id)) {
            continue;
          }
          session->ConsumeProducer(producer.producer_id, producer.user_id);
        }
      },
      base::WrapRefCounted(this), std::move(existing_producers)));
}

void VoiceSession::HandleTransportCreated(const base::Value::Dict& data) {
  const std::string direction = GetString(data, "direction");
  LOG(INFO) << "voice: transport created direction=" << direction;
  const std::string transport_id = GetString(data, "transport_id");
  const nlohmann::json ice_parameters = DictToJson(data.FindDict("ice_parameters"));
  nlohmann::json ice_candidates = nlohmann::json::array();
  if (const base::Value::List* candidates = data.FindList("ice_candidates")) {
    for (const base::Value& candidate : *candidates) {
      ice_candidates.push_back(ValueToJson(candidate));
    }
  }
  const nlohmann::json dtls_parameters =
      DictToJson(data.FindDict("dtls_parameters"));
  const nlohmann::json sctp_parameters =
      DictToJson(data.FindDict("sctp_parameters"));
  if (transport_id.empty() || (direction != "send" && direction != "recv")) {
    Fail("invalid_transport", "Invalid transport response");
    return;
  }
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, std::string direction,
         std::string transport_id, nlohmann::json ice_parameters,
         nlohmann::json ice_candidates, nlohmann::json dtls_parameters,
         nlohmann::json sctp_parameters) {
        if (!session->media_) {
          return;
        }
        if (direction == "send") {
          if (!session->media_->CreateSendTransport(
                  transport_id, ice_parameters, ice_candidates,
                  dtls_parameters, sctp_parameters)) {
            session->Fail("transport_create_failed",
                          "Failed to create send transport");
            return;
          }
          session->send_transport_id_ = transport_id;
          session->send_transport_created_ = true;
          session->MaybeProduce();
        } else {
          if (!session->media_->CreateRecvTransport(
                  transport_id, ice_parameters, ice_candidates,
                  dtls_parameters, sctp_parameters)) {
            session->Fail("transport_create_failed",
                          "Failed to create recv transport");
            return;
          }
          session->recv_transport_id_ = transport_id;
          session->recv_transport_created_ = true;
          session->ConsumePendingProducers();
        }
      },
      base::WrapRefCounted(this), direction, transport_id,
      std::move(ice_parameters), std::move(ice_candidates),
      std::move(dtls_parameters), std::move(sctp_parameters)));
}

void VoiceSession::HandleTransportConnected(const base::Value::Dict& data) {
  const std::string transport_id = GetString(data, "transport_id");
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, std::string transport_id) {
        if (session->media_) {
          session->media_->ResolveConnect(transport_id);
        }
      },
      base::WrapRefCounted(this), transport_id));
}

void VoiceSession::HandleProduced(const base::Value::Dict& data) {
  const std::string request_id = GetString(data, "request_id");
  LOG(INFO) << "voice: produced request=" << request_id
            << " producer=" << GetString(data, "producer_id");
  const std::string producer_id = GetString(data, "producer_id");
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, std::string request_id,
         std::string producer_id) {
        if (session->media_) {
          session->media_->ResolveProduce(request_id, producer_id);
        }
      },
      base::WrapRefCounted(this), request_id, producer_id));
}

void VoiceSession::HandleConsumed(const base::Value::Dict& data) {
  const std::string consumer_id = GetString(data, "consumer_id");
  const std::string producer_id = GetString(data, "producer_id");
  const std::string kind = GetString(data, "kind");
  const nlohmann::json rtp_parameters =
      DictToJson(data.FindDict("rtp_parameters"));
  if (consumer_id.empty() || producer_id.empty() || kind != "audio") {
    return;
  }
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, std::string consumer_id,
         std::string producer_id, std::string kind,
         nlohmann::json rtp_parameters) {
        if (!session->media_) {
          return;
        }
        session->media_operation_in_progress_ = true;
        auto* consumer = session->media_->Consume(
            consumer_id, producer_id, kind, std::move(rtp_parameters));
        session->media_operation_in_progress_ = false;
        if (session->close_pending_) {
          session->CloseMediaOnSignaling();
          return;
        }
        if (!consumer) {
          if (session->reconnecting_.load()) {
            return;
          }
          session->Fail("consume_failed", "Failed to consume remote audio");
          return;
        }
        std::string user_id;
        auto pending = session->pending_consumer_users_.find(producer_id);
        if (pending != session->pending_consumer_users_.end()) {
          user_id = pending->second;
          session->pending_consumer_users_.erase(pending);
        }
        session->consumer_users_[consumer_id] = user_id;
        double volume = 1.0;
        {
          base::AutoLock lock(session->volume_lock_);
          auto it = session->user_volumes_.find(user_id);
          if (it != session->user_volumes_.end()) {
            volume = it->second;
          }
        }
        if (session->PlaybackMutedOnSignaling()) {
          volume = 0.0;
        } else {
          volume *= session->output_volume_.load(std::memory_order_relaxed);
        }
        session->media_->SetConsumerVolume(consumer_id, volume);

        base::Value::Dict resume;
        resume.Set("consumer_id", consumer_id);
        resume.Set("request_id",
                   "resume-consumer-" +
                       std::to_string(session->next_request_id_++));
        session->SendSignal("voice.resume-consumer", std::move(resume));
      },
      base::WrapRefCounted(this), consumer_id, producer_id, kind,
      std::move(rtp_parameters)));
}

void VoiceSession::HandleConsumerResumed(const base::Value::Dict& data) {
  const std::string consumer_id = GetString(data, "consumer_id");
  if (consumer_id.empty()) {
    return;
  }
  LOG(INFO) << "voice: consumer resumed id=" << consumer_id;
}

void VoiceSession::HandleNewProducer(const base::Value::Dict& data) {
  ProducerDescriptor descriptor;
  descriptor.producer_id = GetString(data, "producer_id");
  descriptor.user_id = GetString(data, "user_id");
  if (descriptor.producer_id.empty()) {
    return;
  }
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session,
         ProducerDescriptor descriptor) {
        if (session->recv_transport_created_) {
          session->ConsumeProducer(descriptor.producer_id, descriptor.user_id);
        } else {
          session->pending_producers_.push_back(std::move(descriptor));
        }
      },
      base::WrapRefCounted(this), std::move(descriptor)));
}

void VoiceSession::HandleState(const base::Value::Dict& data) {
  if (const base::Value::List* participants = data.FindList("participants")) {
    std::vector<VoiceParticipant> updated;
    for (const base::Value& entry : *participants) {
      if (!entry.is_dict()) {
        continue;
      }
      VoiceParticipant participant;
      if (VoiceParticipantFromValue(entry.GetDict(), &participant)) {
        if (participant.voice_session_id == self_voice_session_id_) {
          self_muted_ = participant.self_muted;
          server_muted_ = participant.server_muted;
          deafened_ = participant.deafened;
        }
        updated.push_back(std::move(participant));
      }
    }
    state_.participants = std::move(updated);
  }
  DispatchState();
}

void VoiceSession::HandlePeerLeft(const base::Value::Dict& data) {
  const std::string voice_session_id = GetString(data, "voice_session_id");
  if (voice_session_id.empty()) {
    return;
  }
  state_.participants.erase(
      std::remove_if(state_.participants.begin(), state_.participants.end(),
                     [&voice_session_id](const VoiceParticipant& participant) {
                       return participant.voice_session_id == voice_session_id;
                     }),
      state_.participants.end());
  DispatchState();
}

void VoiceSession::HandleSpeaking(const base::Value::Dict& data) {
  const std::string voice_session_id = GetString(data, "voice_session_id");
  const bool speaking = data.FindBool("speaking").value_or(false);
  for (VoiceParticipant& participant : state_.participants) {
    if (participant.voice_session_id == voice_session_id) {
      participant.speaking = speaking;
      break;
    }
  }
  DispatchState();
}

void VoiceSession::HandleServerMuted(const base::Value::Dict& data) {
  server_muted_ = data.FindBool("muted").value_or(false);
  const bool muted = server_muted_.load();
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, bool muted) {
        if (session->audio_engine_) {
          session->audio_engine_->SetLocalAudioEnabled(
              !muted && !session->self_muted_.load() &&
              !session->audio_interrupted_.load());
        }
        if (!muted) {
          session->MaybeProduce();
        }
      },
      base::WrapRefCounted(this), muted));
  for (VoiceParticipant& participant : state_.participants) {
    if (participant.voice_session_id == self_voice_session_id_) {
      participant.server_muted = server_muted_;
    }
  }
  DispatchState();
}

void VoiceSession::HandleLeft(const base::Value::Dict& data) {
  const std::string left_session = GetString(data, "voice_session_id");
  if (!left_session.empty() && self_voice_session_id_ != left_session &&
      (state_.connection_state == VoiceConnectionState::kJoining ||
       state_.connection_state ==
           VoiceConnectionState::kReconnectingSignaling ||
       state_.connection_state ==
           VoiceConnectionState::kReconnectingMedia)) {
    // Stale voice.left from a peer that was replaced by our fresh join.
    return;
  }
  media_disconnect_timer_.Stop();
  retry_timer_.Stop();
  stats_timer_.Stop();
  retry_attempt_ = 0;
  state_.connection_state = VoiceConnectionState::kLeft;
  state_.participants.clear();
  DispatchState();
  CloseMedia(false);
  closed_ = true;
}

void VoiceSession::HandleError(const base::Value::Dict& data) {
  const std::string code = GetString(data, "code");
  const std::string message = GetString(data, "message");
  const std::string request_id = GetString(data, "request_id");
  const bool resume_error =
      !resume_request_id_.empty() && request_id == resume_request_id_;
  const bool join_error =
      !join_request_id_.empty() && request_id == join_request_id_;
  if (reconnecting_.load() && !request_id.empty() && !resume_error &&
      !join_error) {
    // A late error from an operation started before reconnect/fresh join.
    LOG(INFO) << "voice: ignoring stale voice.error code=" << code
              << " request=" << request_id;
    return;
  }
  if (resume_error) {
    resume_request_id_.clear();
    resume_pending_ = false;
    const int64_t elapsed_ms =
        recovery_started_at_.is_null()
            ? -1
            : (base::TimeTicks::Now() - recovery_started_at_).InMilliseconds();
    LOG(WARNING) << "voice: voice_event=voice_resume_failed"
                 << " channel=" << state_.channel_id
                 << " session=" << self_voice_session_id_
                 << " code=" << code
                 << " elapsed_ms=" << elapsed_ms;
    if (code == "voice_session_expired" || code == "voice_not_joined") {
      LOG(INFO) << "voice: resume expired (" << code
                << "), starting fresh join";
      reconnecting_ = false;
      BeginFreshJoin(state_.channel_id,
                     VoiceConnectionState::kReconnectingSignaling);
      return;
    }
    if (!IsTerminalVoiceError(code)) {
      ScheduleReconnectRetry("resume:" + code);
      return;
    }
  } else if (join_error) {
    join_request_id_.clear();
  }
  if (reconnecting_.load() && !IsTerminalVoiceError(code)) {
    LOG(WARNING) << "voice: voice_event=voice_join_failed code=" << code
                 << " request=" << request_id;
    ScheduleReconnectRetry("join:" + code);
    return;
  }
  Fail(code, message);
}

void VoiceSession::MaybeProduce() {
  if (produce_started_ || !send_transport_created_ || !media_) {
    return;
  }
  if (server_muted_) {
    // The owner muted this account before it could publish. Stay in the room
    // without a producer; HandleServerMuted() will publish after unmute.
    connected_ = true;
    PostToMain(base::BindOnce(&VoiceSession::MarkConnected,
                              base::WrapRefCounted(this)));
    return;
  }
  produce_started_ = true;
  if (!audio_engine_ || !audio_engine_->local_track()) {
    Fail("audio_init_failed", "Microphone track is not available");
    return;
  }
  media_operation_in_progress_ = true;
  const bool produced = media_->Produce(audio_engine_->local_track());
  media_operation_in_progress_ = false;
  if (close_pending_) {
    CloseMediaOnSignaling();
    return;
  }
  if (!produced) {
    if (reconnecting_.load()) {
      return;
    }
    Fail("produce_failed", "Failed to publish microphone audio");
    return;
  }
  connected_ = true;
  PostToMain(base::BindOnce(&VoiceSession::MarkConnected,
                            base::WrapRefCounted(this)));
}

void VoiceSession::MarkConnected() {
  const base::TimeTicks now = base::TimeTicks::Now();
  LOG(INFO) << "voice: connected";
  if (!join_started_at_.is_null()) {
    LOG(INFO) << "voice: voice_event=voice_connected"
              << " channel=" << state_.channel_id
              << " session=" << state_.voice_session_id
              << " elapsed_ms="
              << (now - join_started_at_).InMilliseconds();
  }
  if (!recovery_started_at_.is_null()) {
    LOG(INFO) << "voice: voice_event=voice_media_rebuild_done"
              << " channel=" << state_.channel_id
              << " session=" << state_.voice_session_id
              << " elapsed_ms="
              << (now - recovery_started_at_).InMilliseconds();
  }
  join_started_at_ = base::TimeTicks();
  recovery_started_at_ = base::TimeTicks();
  retry_attempt_ = 0;
  state_.connection_state = VoiceConnectionState::kConnected;
  StartStatsTimer();
  DispatchState();
}

void VoiceSession::ConsumePendingProducers() {
  if (!recv_transport_created_ || !media_) {
    return;
  }
  std::vector<ProducerDescriptor> pending;
  pending.swap(pending_producers_);
  for (const ProducerDescriptor& descriptor : pending) {
    ConsumeProducer(descriptor.producer_id, descriptor.user_id);
  }
}

void VoiceSession::ConsumeProducer(const std::string& producer_id,
                                   const std::string& user_id) {
  if (!media_ || producer_id.empty()) {
    return;
  }
  if (producer_id == media_->producer_id() ||
      !consumed_producer_ids_.insert(producer_id).second) {
    return;
  }
  pending_consumer_users_[producer_id] = user_id;
  base::Value::Dict data;
  data.Set("transport_id", recv_transport_id_);
  data.Set("producer_id", producer_id);
  data.Set("rtp_capabilities", JsonToDictOrEmpty(media_->rtp_capabilities()));
  data.Set("request_id", "consume-" + std::to_string(next_request_id_++));
  SendSignal("voice.consume", std::move(data));
}

bool VoiceSession::PlaybackMutedOnSignaling() const {
  return deafened_on_signaling_ || audio_interrupted_on_signaling_;
}

void VoiceSession::ApplyVolumeOnSignaling(const std::string& user_id,
                                          double volume) {
  if (!media_) {
    return;
  }
  const double effective = PlaybackMutedOnSignaling() ?
      0.0 : volume * output_volume_.load(std::memory_order_relaxed);
  for (const auto& entry : consumer_users_) {
    if (entry.second == user_id) {
      media_->SetConsumerVolume(entry.first, effective);
    }
  }
}

void VoiceSession::ApplyAllVolumesOnSignaling() {
  if (!media_) {
    return;
  }
  std::map<std::string, double> volumes;
  {
    base::AutoLock lock(volume_lock_);
    volumes = user_volumes_;
  }
  const bool muted = PlaybackMutedOnSignaling();
  const double output_volume =
      output_volume_.load(std::memory_order_relaxed);
  for (const auto& entry : consumer_users_) {
    double volume = 1.0;
    auto it = volumes.find(entry.second);
    if (it != volumes.end()) {
      volume = it->second;
    }
    volume = muted ? 0.0 : volume * output_volume;
    media_->SetConsumerVolume(entry.first, volume);
  }
}

void VoiceSession::CloseMedia(bool wait) {
  if (!audio_engine_ || !audio_engine_->signaling_thread()) {
    media_.reset();
    return;
  }
  if (OnSignalingThread()) {
    CloseMediaOnSignaling();
    return;
  }
  if (!wait) {
    // During join, a media operation may be blocked waiting for the main
    // thread. Never block the main thread in that state; the posted task runs
    // after the in-flight operation has completed.
    PostToSignaling(base::BindOnce(
        [](scoped_refptr<VoiceSession> session) {
          session->CloseMediaOnSignaling();
        },
        base::WrapRefCounted(this)));
    return;
  }
  base::WaitableEvent event;
  PostToSignaling(base::BindOnce(
      [](scoped_refptr<VoiceSession> session, base::WaitableEvent* event) {
        session->CloseMediaOnSignaling();
        event->Signal();
      },
      base::WrapRefCounted(this), &event));
  event.Wait();
}

void VoiceSession::CloseMediaOnSignaling() {
  if (media_operation_in_progress_) {
    close_pending_ = true;
    return;
  }
  close_pending_ = false;
  if (audio_engine_) {
    audio_engine_->SetLocalAudioEnabled(false);
  }
  has_media_ = false;
  media_.reset();
  consumed_producer_ids_.clear();
  consumer_users_.clear();
  pending_consumer_users_.clear();
  send_transport_created_ = false;
  recv_transport_created_ = false;
  produce_started_ = false;
  connected_ = false;
}

void VoiceSession::Fail(const std::string& code, const std::string& message) {
  if (!main_task_runner_->RunsTasksInCurrentSequence()) {
    PostToMain(base::BindOnce(&VoiceSession::Fail,
                              base::WrapRefCounted(this), code,
                              message));
    return;
  }
  LOG(ERROR) << "voice: session_error code=" << code
             << " message=" << message;
  LOG(INFO) << "voice: voice_event=voice_session_error"
            << " channel=" << state_.channel_id
            << " session=" << state_.voice_session_id
            << " code=" << code;
  media_disconnect_timer_.Stop();
  retry_timer_.Stop();
  stats_timer_.Stop();
  retry_attempt_ = 0;
  join_request_id_.clear();
  join_sent_ = false;
  state_.connection_state = VoiceConnectionState::kError;
  state_.error_code = code;
  state_.error_message = message;
  DispatchState();
  CloseMedia(false);
  closed_ = true;
}

}  // namespace velo
