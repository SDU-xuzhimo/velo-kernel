// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/audio_engine.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "api/audio/audio_processing.h"
#include "api/audio/builtin_audio_processing_builder.h"
#include "api/audio_options.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/create_modular_peer_connection_factory.h"
#include "api/enable_media.h"
#include "api/environment/environment_factory.h"
#include "api/rtc_event_log/rtc_event_log_factory.h"
#include "base/logging.h"
#include "mediasoupclient.hpp"
#include "modules/audio_processing/audio_buffer.h"
#include "velo/features/voice/audio_device_factory.h"

namespace velo {

namespace {

class CaptureGainProcessor : public webrtc::CustomProcessing {
 public:
  explicit CaptureGainProcessor(std::atomic<double>* gain) : gain_(gain) {}

  void Initialize(int sample_rate_hz, int num_channels) override {}

  void Process(webrtc::AudioBuffer* audio) override {
    if (!audio || !gain_) {
      return;
    }
    const double gain = gain_->load(std::memory_order_relaxed);
    if (gain == 1.0) {
      return;
    }
    const size_t channels = audio->num_channels();
    const size_t frames = audio->num_frames();
    float* const* channel_data = audio->channels();
    for (size_t channel = 0; channel < channels; ++channel) {
      for (size_t frame = 0; frame < frames; ++frame) {
        channel_data[channel][frame] = static_cast<float>(
            channel_data[channel][frame] * gain);
      }
    }
  }

  std::string ToString() const override { return "VeloCaptureGain"; }

  void SetRuntimeSetting(
      webrtc::AudioProcessing::RuntimeSetting setting) override {}

 private:
  raw_ptr<std::atomic<double>> gain_;
};

}  // namespace

AudioEngine::AudioEngine(AudioDeviceFactory* audio_device_factory)
    : audio_device_factory_(audio_device_factory) {}

AudioEngine::~AudioEngine() {
  Shutdown();
}

bool AudioEngine::Initialize() {
  if (initialized_) {
    return true;
  }
  if (!audio_device_factory_) {
    LOG(ERROR) << "voice: no platform AudioDeviceFactory was injected";
    return false;
  }

  network_thread_ = webrtc::Thread::CreateWithSocketServer();
  worker_thread_ = webrtc::Thread::Create();
  signaling_thread_ = webrtc::Thread::Create();
  if (!network_thread_ || !worker_thread_ || !signaling_thread_) {
    LOG(ERROR) << "voice: failed to create WebRTC threads";
    Shutdown();
    return false;
  }
  network_thread_->SetName("velo-voice-network", nullptr);
  worker_thread_->SetName("velo-voice-worker", nullptr);
  signaling_thread_->SetName("velo-voice-signaling", nullptr);
  if (!network_thread_->Start() || !worker_thread_->Start() ||
      !signaling_thread_->Start()) {
    LOG(ERROR) << "voice: failed to start WebRTC threads";
    Shutdown();
    return false;
  }

  environment_ = webrtc::CreateEnvironment();
  if (!audio_device_factory_->InitializePlatform()) {
    LOG(ERROR) << "voice: failed to initialize platform audio";
    Shutdown();
    return false;
  }
  platform_audio_initialized_ = true;
  adm_ = audio_device_factory_->Create(*environment_);
  if (!adm_) {
    LOG(ERROR) << "voice: failed to create platform audio device module";
    Shutdown();
    return false;
  }

  webrtc::PeerConnectionFactoryDependencies dependencies;
  dependencies.env = *environment_;
  dependencies.network_thread = network_thread_.get();
  dependencies.worker_thread = worker_thread_.get();
  dependencies.signaling_thread = signaling_thread_.get();
  dependencies.adm = adm_;
  dependencies.audio_encoder_factory =
      webrtc::CreateBuiltinAudioEncoderFactory();
  dependencies.audio_decoder_factory =
      webrtc::CreateBuiltinAudioDecoderFactory();
  auto audio_processing_builder =
      std::make_unique<webrtc::BuiltinAudioProcessingBuilder>();
  audio_processing_builder->SetCapturePostProcessing(
      std::make_unique<CaptureGainProcessor>(&input_volume_));
  dependencies.audio_processing_builder = std::move(audio_processing_builder);
  dependencies.event_log_factory = std::make_unique<webrtc::RtcEventLogFactory>();
  webrtc::EnableMedia(dependencies);

  factory_ = webrtc::CreateModularPeerConnectionFactory(
      std::move(dependencies));
  if (!factory_) {
    LOG(ERROR) << "voice: failed to create PeerConnectionFactory";
    Shutdown();
    return false;
  }

  // libmediasoupclient uses WebRTC's BoringSSL adapter for DTLS.
  mediasoupclient::Initialize();
  initialized_ = true;
  return true;
}

void AudioEngine::Shutdown() {
  local_track_ = nullptr;
  local_source_ = nullptr;
  if (factory_) {
    mediasoupclient::Cleanup();
  }
  factory_ = nullptr;
  adm_ = nullptr;
  environment_.reset();
  if (platform_audio_initialized_) {
    audio_device_factory_->ShutdownPlatform();
    platform_audio_initialized_ = false;
  }

  if (signaling_thread_) {
    signaling_thread_->Stop();
    signaling_thread_.reset();
  }
  if (worker_thread_) {
    worker_thread_->Stop();
    worker_thread_.reset();
  }
  if (network_thread_) {
    network_thread_->Stop();
    network_thread_.reset();
  }
  initialized_ = false;
}

bool AudioEngine::StartLocalAudio() {
  if (!factory_) {
    return false;
  }
  if (!local_source_) {
    local_source_ = factory_->CreateAudioSource(webrtc::AudioOptions());
  }
  if (!local_source_) {
    LOG(ERROR) << "voice: failed to create AudioSource";
    return false;
  }
  if (!local_track_) {
    local_track_ = factory_->CreateAudioTrack("velo-microphone",
                                               local_source_.get());
  }
  if (!local_track_) {
    LOG(ERROR) << "voice: failed to create AudioTrack";
    return false;
  }
  return true;
}

void AudioEngine::SetLocalAudioEnabled(bool enabled) {
  if (local_track_) {
    local_track_->set_enabled(enabled);
  }
}

void AudioEngine::SetLocalAudioVolume(double volume) {
  input_volume_.store(std::clamp(volume, 0.0, 1.0),
                      std::memory_order_relaxed);
}

}  // namespace velo
