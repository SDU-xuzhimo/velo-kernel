// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_VOICE_SESSION_H_
#define VELO_FEATURES_VOICE_VOICE_SESSION_H_

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/synchronization/lock.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "base/time/time.h"
#include "base/values.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/signaling/signaling_client.h"
#include "velo/features/voice/mediasoup_session.h"
#include "velo/features/voice/voice_types.h"

namespace velo {

class AudioEngine;
class VoiceSession;

// VoiceSession owns timers bound to the main task runner, so the final ref
// must be released on the main sequence even when a signaling-thread task
// happens to hold the last reference.
struct VoiceSessionDeletionTraits {
  static void Destruct(const VoiceSession* session);

 private:
  static void DeleteOnMain(const VoiceSession* session);
};

// One join attempt. Media operations run on AudioEngine's WebRTC signaling
// thread; signaling/state operations run on the main task runner.
class VoiceSession
    : public base::RefCountedThreadSafe<VoiceSession,
                                        VoiceSessionDeletionTraits>,
      public MediasoupSession::Delegate {
 public:
  VoiceSession(AudioEngine* audio_engine,
               SignalingClient* signaling,
               EventDispatcher* dispatcher,
               scoped_refptr<base::SequencedTaskRunner> main_task_runner);

  VoiceSession(const VoiceSession&) = delete;
  VoiceSession& operator=(const VoiceSession&) = delete;

  void Join(const std::string& channel_id);
  void Leave();
  void OnSignalingDisconnected();
  void Resume();
  void SetMuted(bool muted);
  void SetDeafened(bool deafened);
  void SetOutputVolume(double volume);
  // Platform-neutral audio interruption (e.g. Android AudioFocus loss,
  // Windows endpoint/session loss). Pauses local capture and remote playback
  // while preserving user mute/deafen/volume preferences.
  void SetAudioInterrupted(bool interrupted);
  void SetParticipantVolume(const std::string& user_id, double volume);
  void ServerMute(const std::string& target_user_id, bool muted);

  void HandleSignalingMessage(const std::string& type,
                              const base::Value::Dict& data);

  const VoiceState& state() const { return state_; }
  bool IsReconnecting() const { return reconnecting_.load(); }
  std::string GetStateJson() const;

  // MediasoupSession::Delegate:
  void OnConnectTransport(const std::string& transport_id,
                          const std::string& dtls_parameters_json) override;
  void OnProduce(const std::string& request_id,
                 const std::string& transport_id,
                 const std::string& kind,
                 const std::string& rtp_parameters_json,
                 const std::string& app_data_json) override;
  void OnSessionError(const std::string& code,
                      const std::string& message) override;
  void OnTransportConnectionState(const std::string& state) override;

 private:
  friend class base::RefCountedThreadSafe<VoiceSession,
                                          VoiceSessionDeletionTraits>;
  friend struct VoiceSessionDeletionTraits;
  ~VoiceSession() override;

  struct ProducerDescriptor {
    std::string producer_id;
    std::string user_id;
  };

  bool SendSignal(const std::string& type, base::Value::Dict data);
  void SendSignalOnMain(const std::string& type, base::Value::Dict data);
  void DispatchEvent(const std::string& type, base::Value::Dict data);
  void DispatchEventOnMain(const std::string& type, base::Value::Dict data);
  void DispatchState();
  void PostToMain(base::OnceClosure task);
  void PostToSignaling(base::OnceClosure task);
  bool OnSignalingThread() const;

  void HandleJoined(const base::Value::Dict& data);
  void HandleResumed(const base::Value::Dict& data);
  void BeginFreshJoin(const std::string& channel_id,
                      VoiceConnectionState initial_state =
                          VoiceConnectionState::kJoining);
  void HandleTransportConnectionStateOnMain(const std::string& state);
  void StartMediaRecovery(const std::string& reason);
  void OnMediaDisconnectTimeout();
  void StartStatsTimer();
  void OnStatsTimer();
  void LogStatsOnSignaling(const std::string& session_id);
  void ScheduleReconnectRetry(const std::string& reason);
  void OnReconnectRetry();
  void HandleTransportCreated(const base::Value::Dict& data);
  void HandleTransportConnected(const base::Value::Dict& data);
  void HandleProduced(const base::Value::Dict& data);
  void HandleConsumed(const base::Value::Dict& data);
  void HandleConsumerResumed(const base::Value::Dict& data);
  void HandleNewProducer(const base::Value::Dict& data);
  void HandleState(const base::Value::Dict& data);
  void HandlePeerLeft(const base::Value::Dict& data);
  void HandleSpeaking(const base::Value::Dict& data);
  void HandleServerMuted(const base::Value::Dict& data);
  void HandleLeft(const base::Value::Dict& data);
  void HandleError(const base::Value::Dict& data);

  void MaybeProduce();
  void MarkConnected();
  void ConsumePendingProducers();
  void ConsumeProducer(const std::string& producer_id,
                       const std::string& user_id);
  bool PlaybackMutedOnSignaling() const;
  void ApplyVolumeOnSignaling(const std::string& user_id, double volume);
  void ApplyAllVolumesOnSignaling();
  void CloseMedia(bool wait = true);
  void CloseMediaOnSignaling();
  void Fail(const std::string& code, const std::string& message);

  raw_ptr<AudioEngine> audio_engine_;
  raw_ptr<SignalingClient> signaling_;
  raw_ptr<EventDispatcher> dispatcher_;
  scoped_refptr<base::SequencedTaskRunner> main_task_runner_;
  VoiceState state_;
  std::unique_ptr<MediasoupSession> media_;
  std::string self_user_id_;
  std::string self_voice_session_id_;
  std::string send_transport_id_;
  std::string recv_transport_id_;
  bool send_transport_created_ = false;
  bool recv_transport_created_ = false;
  bool produce_started_ = false;
  std::atomic<bool> connected_{false};
  bool media_operation_in_progress_ = false;
  bool close_pending_ = false;
  bool closed_ = false;
  bool resume_pending_ = false;
  std::string resume_request_id_;
  std::atomic<bool> reconnecting_{false};
  std::atomic<bool> has_media_{false};
  base::OneShotTimer media_disconnect_timer_;
  base::OneShotTimer retry_timer_;
  base::RepeatingTimer stats_timer_;
  base::TimeTicks join_started_at_;
  base::TimeTicks recovery_started_at_;
  std::string join_request_id_;
  bool join_sent_ = false;
  int retry_attempt_ = 0;
  std::atomic<bool> self_muted_{false};
  std::atomic<bool> server_muted_{false};
  std::atomic<bool> audio_interrupted_{false};
  std::atomic<double> output_volume_{1.0};
  bool deafened_ = false;
  // Signaling-thread-only mirrors used when applying local/remote audio.
  bool deafened_on_signaling_ = false;
  bool audio_interrupted_on_signaling_ = false;
  std::vector<ProducerDescriptor> pending_producers_;
  std::map<std::string, std::string> pending_consumer_users_;
  std::map<std::string, std::string> consumer_users_;
  std::set<std::string> consumed_producer_ids_;
  std::map<std::string, double> user_volumes_;
  base::Lock volume_lock_;
  uint64_t next_request_id_ = 1;
};

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_VOICE_SESSION_H_
