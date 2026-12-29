// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/audio_device_factory.h"

namespace velo {

bool AudioDeviceFactory::InitializePlatform() {
  return true;
}

void AudioDeviceFactory::ShutdownPlatform() {}

}  // namespace velo
