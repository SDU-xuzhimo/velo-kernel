// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_RUNTIME_VELO_ANDROID_RUNTIME_FACTORY_H_
#define VELO_PLATFORM_ANDROID_RUNTIME_VELO_ANDROID_RUNTIME_FACTORY_H_

#include <memory>
#include <string>

#include "velo/app/runtime/velo_runtime.h"
#include "velo/core/chromium/network/network_service.h"

namespace velo {

// Android-specific assembly result. The JNI bridge owns both handles; the
// network service is also retained by ChromiumWebSocketTransport.
struct VeloAndroidRuntime {
  VeloAndroidRuntime(std::unique_ptr<VeloRuntime> runtime,
                     std::shared_ptr<VeloNetworkService> network_service);
  VeloAndroidRuntime(const VeloAndroidRuntime&) = delete;
  VeloAndroidRuntime& operator=(const VeloAndroidRuntime&) = delete;
  VeloAndroidRuntime(VeloAndroidRuntime&&);
  VeloAndroidRuntime& operator=(VeloAndroidRuntime&&);
  ~VeloAndroidRuntime();

  std::unique_ptr<VeloRuntime> runtime;
  std::shared_ptr<VeloNetworkService> network_service;
};

VeloAndroidRuntime CreateAndroidVeloRuntime(
    const std::string& auth_base_url,
    const std::string& signaling_url,
    const std::string& storage_dir);

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_RUNTIME_VELO_ANDROID_RUNTIME_FACTORY_H_
