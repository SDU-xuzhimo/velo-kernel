// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/network/chromium_websocket_transport.h"

#include <utility>

#include "base/logging.h"
#include "net/base/net_errors.h"
#include "velo/core/chromium/network/network_service.h"

namespace velo {

ChromiumWebSocketTransport::ChromiumWebSocketTransport(
    std::shared_ptr<VeloNetworkService> network)
    : network_(std::move(network)) {}

ChromiumWebSocketTransport::~ChromiumWebSocketTransport() {
  Close();
  delegate_ = nullptr;
}

void ChromiumWebSocketTransport::Connect(
    const std::string& url,
    WebSocketTransportDelegate* delegate) {
  if (!network_) {
    if (delegate) {
      delegate->OnError(net::ERR_FAILED);
    }
    return;
  }
  delegate_ = delegate;
  connected_ = true;
  network_->ConnectWebSocket(connection_id_, url, this);
}

void ChromiumWebSocketTransport::SendText(const std::string& text) {
  if (network_ && connected_) {
    network_->SendWebSocketText(connection_id_, text);
  }
}

void ChromiumWebSocketTransport::Close() {
  if (network_ && connected_) {
    connected_ = false;
    network_->CloseWebSocket(connection_id_);
  }
}

void ChromiumWebSocketTransport::OnOpen() {
  if (delegate_) {
    delegate_->OnOpen();
  }
}

void ChromiumWebSocketTransport::OnTextMessage(const std::string& text) {
  if (delegate_) {
    delegate_->OnTextMessage(text);
  }
}

void ChromiumWebSocketTransport::OnClose(int code, const std::string& reason) {
  connected_ = false;
  if (delegate_) {
    delegate_->OnClose(code, reason);
  }
}

void ChromiumWebSocketTransport::OnError(int net_error) {
  connected_ = false;
  LOG(INFO) << "[velo.signaling] websocket error " << net_error;
  if (delegate_) {
    delegate_->OnError(net_error);
  }
}

}  // namespace velo
