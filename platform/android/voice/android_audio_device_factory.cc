// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/voice/android_audio_device_factory.h"

#include <memory>

#include "sdk/android/native_api/audio_device_module/audio_device_android.h"

namespace velo {

namespace {

class AndroidAudioDeviceFactory : public AudioDeviceFactory {
 public:
  webrtc::scoped_refptr<webrtc::AudioDeviceModule> Create(
      const webrtc::Environment& environment) override {
    return webrtc::CreateAndroidAudioDeviceModule(
        environment, webrtc::AudioDeviceModule::kPlatformDefaultAudio);
  }
};

}  // namespace

std::unique_ptr<AudioDeviceFactory> CreatePlatformAudioDeviceFactory() {
  return std::make_unique<AndroidAudioDeviceFactory>();
}

}  // namespace velo
