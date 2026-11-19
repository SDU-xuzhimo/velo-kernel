// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_SIGNALING_SIGNALING_TRANSPORT_H_
#define VELO_CORE_SERVICES_SIGNALING_SIGNALING_TRANSPORT_H_

#include <string>

namespace velo {

class SignalingTransportDelegate {
 public:
  virtual ~SignalingTransportDelegate() = default;

  virtual void OnTransportOpen() = 0;
  virtual void OnTransportText(const std::string& text) = 0;
  virtual void OnTransportClosed(int code, const std::string& reason) = 0;
  virtual void OnTransportError() = 0;
};

// 平台无关的信令传输接口；当前由 Chromium WebSocket 实现。
class SignalingTransport {
 public:
  virtual ~SignalingTransport() = default;

  virtual void Connect(const std::string& url,
                       SignalingTransportDelegate* delegate) = 0;
  virtual void SendText(const std::string& text) = 0;
  virtual void Close() = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_SIGNALING_SIGNALING_TRANSPORT_H_
