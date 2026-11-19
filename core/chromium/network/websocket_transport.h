// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_NETWORK_WEBSOCKET_TRANSPORT_H_
#define VELO_CORE_CHROMIUM_NETWORK_WEBSOCKET_TRANSPORT_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "velo/core/chromium/network/web_socket_client.h"
#include "velo/core/services/signaling/signaling_transport.h"

namespace velo {

class VeloNetworkService;

// SignalingTransport 的 Chromium 实现：包装 browser 进程 WebSocket。
class ChromiumWebSocketTransport : public SignalingTransport,
                                   public VeloWebSocketClient::Delegate {
 public:
  explicit ChromiumWebSocketTransport(
      std::shared_ptr<VeloNetworkService> network);
  ChromiumWebSocketTransport(const ChromiumWebSocketTransport&) = delete;
  ChromiumWebSocketTransport& operator=(const ChromiumWebSocketTransport&) =
      delete;
  ~ChromiumWebSocketTransport() override;

  // SignalingTransport:
  void Connect(const std::string& url,
               SignalingTransportDelegate* delegate) override;
  void SendText(const std::string& text) override;
  void Close() override;

  // VeloWebSocketClient::Delegate:
  void OnOpen() override;
  void OnTextMessage(const std::string& text) override;
  void OnClose(int code, const std::string& reason) override;
  void OnError(int net_error) override;

 private:
  std::shared_ptr<VeloNetworkService> network_;
  raw_ptr<SignalingTransportDelegate> delegate_ = nullptr;
  const int connection_id_ = 1;
  bool connected_ = false;
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_NETWORK_WEBSOCKET_TRANSPORT_H_
