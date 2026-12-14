// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_AUDIO_DEVICE_FACTORY_H_
#define VELO_FEATURES_VOICE_AUDIO_DEVICE_FACTORY_H_

#include "api/audio/audio_device.h"
#include "api/environment/environment.h"
#include "api/scoped_refptr.h"

namespace velo {

// Shared voice core only knows this boundary. Android injects
// CreateAndroidAudioDeviceModule, Windows will inject
// CreateWindowsCoreAudioAudioDeviceModule.
class AudioDeviceFactory {
 public:
  virtual ~AudioDeviceFactory() = default;

  virtual webrtc::scoped_refptr<webrtc::AudioDeviceModule> Create(
      const webrtc::Environment& environment) = 0;
};

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_AUDIO_DEVICE_FACTORY_H_
