// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_NET_WEBSOCKET_TRANSPORT_H_
#define VELO_CORE_SERVICES_NET_WEBSOCKET_TRANSPORT_H_

#include <string>

namespace velo {

class WebSocketTransportDelegate {
 public:
  virtual ~WebSocketTransportDelegate() = default;

  virtual void OnOpen() = 0;
  virtual void OnTextMessage(const std::string& text) = 0;
  virtual void OnClose(int code, const std::string& reason) = 0;
  virtual void OnError(int net_error) = 0;
};

// 平台无关的 WebSocket 传输接口；当前由 Chromium WebSocket 实现。
class WebSocketTransport {
 public:
  virtual ~WebSocketTransport() = default;

  virtual void Connect(const std::string& url,
                       WebSocketTransportDelegate* delegate) = 0;
  virtual void SendText(const std::string& text) = 0;
  virtual void Close() = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_NET_WEBSOCKET_TRANSPORT_H_
