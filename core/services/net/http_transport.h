// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_NET_HTTP_TRANSPORT_H_
#define VELO_CORE_SERVICES_NET_HTTP_TRANSPORT_H_

#include <map>
#include <string>

#include "base/functional/callback.h"

namespace velo {

// 一次应用级 HTTP 请求。认证请求只允许发往可信 Velo 服务端。
struct HttpRequest {
  HttpRequest();
  HttpRequest(const HttpRequest&);
  HttpRequest& operator=(const HttpRequest&);
  ~HttpRequest();

  std::string method;  // GET / POST / DELETE
  std::string url;
  std::map<std::string, std::string> headers;
  std::string body;
  // 认证请求默认不跟随重定向，避免 Authorization 被转发到其他 Origin。
  bool follow_redirects = false;
  // 0 表示使用传输层默认值。崩溃符号化等慢接口可单独放宽。
  int timeout_seconds = 0;
};

struct HttpResponse {
  HttpResponse();
  HttpResponse(const HttpResponse&);
  HttpResponse& operator=(const HttpResponse&);
  ~HttpResponse();

  // 0 表示请求成功到达 HTTP 层；否则为 Chromium net error。
  int net_error = 0;
  // net_error == 0 时有效。
  int status_code = 0;
  std::string body;
  std::map<std::string, std::string> headers;
};

using HttpCallback = base::OnceCallback<void(HttpResponse)>;

// 平台无关的 HTTP 传输接口。实现负责异步执行，并在调用方所属 Sequence
// 上回调；网络错误与 HTTP 状态码必须分开表达。
class HttpTransport {
 public:
  virtual ~HttpTransport() = default;

  virtual void Send(HttpRequest request, HttpCallback callback) = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_NET_HTTP_TRANSPORT_H_
