// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/voice/velo_windows_audio_device_factory.h"

#include <memory>

#include "base/win/scoped_com_initializer.h"
#include "modules/audio_device/include/audio_device_factory.h"

namespace velo {

namespace {

class WindowsAudioDeviceFactory : public AudioDeviceFactory {
 public:
  bool InitializePlatform() override {
    com_initializer_ = std::make_unique<base::win::ScopedCOMInitializer>(
        base::win::ScopedCOMInitializer::kMTA,
        base::win::ScopedCOMInitializer::Uninitialization::kBlockPremature);
    if (!com_initializer_->Succeeded()) {
      com_initializer_.reset();
      return false;
    }
    return true;
  }

  void ShutdownPlatform() override { com_initializer_.reset(); }

  webrtc::scoped_refptr<webrtc::AudioDeviceModule> Create(
      const webrtc::Environment& environment) override {
    return webrtc::CreateWindowsCoreAudioAudioDeviceModule(
        environment, /*automatic_restart=*/true);
  }

 private:
  std::unique_ptr<base::win::ScopedCOMInitializer> com_initializer_;
};

}  // namespace

std::unique_ptr<AudioDeviceFactory> CreatePlatformAudioDeviceFactory() {
  return std::make_unique<WindowsAudioDeviceFactory>();
}

}  // namespace velo
