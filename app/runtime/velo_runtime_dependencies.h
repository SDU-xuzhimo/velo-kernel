// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_APP_RUNTIME_VELO_RUNTIME_DEPENDENCIES_H_
#define VELO_APP_RUNTIME_VELO_RUNTIME_DEPENDENCIES_H_

#include <memory>

#include "velo/core/services/voice/voice_controller.h"

namespace velo {

class DownloadStore;
class DownloadTransport;
class EventDispatcher;
class HttpTransport;
class MessageStore;
class TokenStore;
class UploadStore;
class UploadTransport;
class WebSocketTransport;

// Fully constructed platform dependencies. VeloRuntime owns these after
// construction and performs the internal assembly exactly once.
struct VeloRuntimeDependencies {
  VeloRuntimeDependencies();
  VeloRuntimeDependencies(const VeloRuntimeDependencies&) = delete;
  VeloRuntimeDependencies& operator=(const VeloRuntimeDependencies&) = delete;
  VeloRuntimeDependencies(VeloRuntimeDependencies&&);
  VeloRuntimeDependencies& operator=(VeloRuntimeDependencies&&);
  ~VeloRuntimeDependencies();

  std::unique_ptr<EventDispatcher> event_dispatcher;
  std::unique_ptr<HttpTransport> http_transport;
  std::unique_ptr<TokenStore> token_store;
  std::unique_ptr<WebSocketTransport> signaling_transport;
  std::unique_ptr<MessageStore> message_store;
  std::unique_ptr<UploadTransport> upload_transport;
  std::unique_ptr<UploadStore> upload_store;
  std::unique_ptr<DownloadTransport> download_transport;
  std::unique_ptr<DownloadStore> download_store;
  std::unique_ptr<VoiceModuleFactory> voice_module_factory;
};

}  // namespace velo

#endif  // VELO_APP_RUNTIME_VELO_RUNTIME_DEPENDENCIES_H_
