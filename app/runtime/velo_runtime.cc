// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/app/runtime/velo_runtime.h"

#include "base/logging.h"
#include "velo/app/session/session_manager.h"
#include "velo/core/services/auth/auth_client.h"

namespace velo {

VeloRuntime::VeloRuntime() = default;
VeloRuntime::~VeloRuntime() = default;

std::string VeloRuntime::GetState() const {
  return running_ ? "running" : "stopped";
}

void VeloRuntime::InitializeAuth(
    std::unique_ptr<HttpTransport> http_transport,
    std::unique_ptr<TokenStore> token_store,
    std::string base_url) {
  session_manager_.reset();
  auth_client_.reset();
  token_store_.reset();
  http_transport_.reset();

  http_transport_ = std::move(http_transport);
  token_store_ = std::move(token_store);
  auth_client_ = std::make_unique<AuthClient>(http_transport_.get(),
                                              std::move(base_url));
  session_manager_ = std::make_unique<SessionManager>(
      auth_client_.get(), token_store_.get(), &event_dispatcher_);
}

std::string VeloRuntime::GetAuthState() const {
  return session_manager_ ? session_manager_->GetStateString()
                          : "uninitialized";
}

void VeloRuntime::Start() {
  if (running_) {
    return;
  }
  running_ = true;
  LOG(INFO) << "[velo] runtime started";
  event_dispatcher_.Dispatch("started", "");
}

void VeloRuntime::Stop() {
  if (!running_) {
    return;
  }
  running_ = false;
  LOG(INFO) << "[velo] runtime stopped";
  event_dispatcher_.Dispatch("stopped", "");
}

std::string VeloRuntime::Ping(const std::string& message) {
  LOG(INFO) << "[velo] ping: " << message;
  event_dispatcher_.Dispatch("ping", message);
  return "pong:" + message;
}

}  // namespace velo
