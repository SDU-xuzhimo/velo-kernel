// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_NETWORK_HTTP_TRANSPORT_H_
#define VELO_CORE_CHROMIUM_NETWORK_HTTP_TRANSPORT_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "velo/core/services/net/http_transport.h"

namespace net {
class HttpResponseHeaders;
}  // namespace net

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace velo {

// 基于 Chromium Network Service 的 HttpTransport 实现。
// 只在创建它的 Sequence（browser UI 线程）上调用；回调也在该 Sequence。
class ChromiumHttpTransport : public HttpTransport {
 public:
  explicit ChromiumHttpTransport(
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  ChromiumHttpTransport(const ChromiumHttpTransport&) = delete;
  ChromiumHttpTransport& operator=(const ChromiumHttpTransport&) = delete;
  ~ChromiumHttpTransport() override;

  // HttpTransport:
  void Send(HttpRequest request, HttpCallback callback) override;

 private:
  void OnComplete(uint64_t request_id,
                  HttpCallback callback,
                  std::optional<std::string> body);
  void OnHeadersComplete(
      uint64_t request_id,
      HttpCallback callback,
      scoped_refptr<net::HttpResponseHeaders> headers);

  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  std::map<uint64_t, std::unique_ptr<network::SimpleURLLoader>> pending_;
  uint64_t next_request_id_ = 1;

  SEQUENCE_CHECKER(sequence_checker_);
  // 必须是最后一个成员。
  base::WeakPtrFactory<ChromiumHttpTransport> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_NETWORK_HTTP_TRANSPORT_H_
