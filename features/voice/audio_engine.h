// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_AUDIO_ENGINE_H_
#define VELO_FEATURES_VOICE_AUDIO_ENGINE_H_

#include <atomic>
#include <memory>
#include <optional>

#include "api/audio/audio_device.h"
#include "api/environment/environment.h"
#include "api/media_stream_interface.h"
#include "api/peer_connection_interface.h"
#include "api/scoped_refptr.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "rtc_base/thread.h"

namespace velo {

class AudioDeviceFactory;

// Owns the WebRTC factory, platform AudioDeviceModule and the local microphone
// track. One instance is shared by all voice sessions in the process.
class AudioEngine : public base::RefCountedThreadSafe<AudioEngine> {
 public:
  explicit AudioEngine(AudioDeviceFactory* audio_device_factory);
  AudioEngine(const AudioEngine&) = delete;
  AudioEngine& operator=(const AudioEngine&) = delete;

  bool Initialize();
  void Shutdown();

  bool initialized() const { return initialized_; }
  webrtc::PeerConnectionFactoryInterface* factory() const {
    return factory_.get();
  }
  webrtc::Thread* signaling_thread() const { return signaling_thread_.get(); }
  webrtc::AudioTrackInterface* local_track() const { return local_track_.get(); }

  bool StartLocalAudio();
  void SetLocalAudioEnabled(bool enabled);
  void SetLocalAudioVolume(double volume);

 private:
  friend class base::RefCountedThreadSafe<AudioEngine>;
  ~AudioEngine();

  raw_ptr<AudioDeviceFactory> audio_device_factory_;
  std::atomic<double> input_volume_{1.0};
  bool initialized_ = false;
  bool platform_audio_initialized_ = false;
  std::unique_ptr<webrtc::Thread> network_thread_;
  std::unique_ptr<webrtc::Thread> worker_thread_;
  std::unique_ptr<webrtc::Thread> signaling_thread_;
  std::optional<webrtc::Environment> environment_;
  webrtc::scoped_refptr<webrtc::AudioDeviceModule> adm_;
  webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory_;
  webrtc::scoped_refptr<webrtc::AudioSourceInterface> local_source_;
  webrtc::scoped_refptr<webrtc::AudioTrackInterface> local_track_;
};

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_AUDIO_ENGINE_H_
