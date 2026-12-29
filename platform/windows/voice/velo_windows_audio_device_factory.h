// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VOICE_VELO_WINDOWS_AUDIO_DEVICE_FACTORY_H_
#define VELO_PLATFORM_WINDOWS_VOICE_VELO_WINDOWS_AUDIO_DEVICE_FACTORY_H_

#include <memory>

#include "velo/features/voice/audio_device_factory.h"

namespace velo {

std::unique_ptr<AudioDeviceFactory> CreatePlatformAudioDeviceFactory();

}  // namespace velo

#endif  // VELO_PLATFORM_WINDOWS_VOICE_VELO_WINDOWS_AUDIO_DEVICE_FACTORY_H_
