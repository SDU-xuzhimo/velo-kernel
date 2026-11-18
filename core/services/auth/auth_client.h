// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_AUTH_AUTH_CLIENT_H_
#define VELO_CORE_SERVICES_AUTH_AUTH_CLIENT_H_

#include <cstdint>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "velo/core/services/auth/http_transport.h"
#include "velo/core/services/identity/device.h"
#include "velo/core/services/identity/user.h"

namespace velo {

struct AuthSession {
  AuthSession();
  AuthSession(const AuthSession&);
  AuthSession& operator=(const AuthSession&);
  ~AuthSession();

  std::string id;
  std::string token;
  int64_t expires_at_ms = 0;
  int64_t absolute_expires_at_ms = 0;
};

// 一次认证请求的完整结果。网络错误与 HTTP/业务错误分开表达。
struct AuthResult {
  AuthResult();
  AuthResult(const AuthResult&);
  AuthResult& operator=(const AuthResult&);
  ~AuthResult();

  bool ok = false;
  int net_error = 0;
  int status_code = 0;
  std::string error_code;
  std::string error_message;
  User user;
  AuthSession session;
};

using AuthResultCallback = base::OnceCallback<void(AuthResult)>;

// 认证协议客户端：只负责请求/响应，不维护全局登录态，也不持久化 Token。
class AuthClient {
 public:
  AuthClient(HttpTransport* transport, std::string base_url);
  AuthClient(const AuthClient&) = delete;
  AuthClient& operator=(const AuthClient&) = delete;
  ~AuthClient();

  void Register(const std::string& username,
                const std::string& password,
                const Device& device,
                AuthResultCallback callback);
  void Login(const std::string& username,
             const std::string& password,
             const Device& device,
             AuthResultCallback callback);
  // 校验本地保存的 Token，返回最新的 user/session（响应不含 Token）。
  void ValidateSession(const std::string& token, AuthResultCallback callback);
  void Logout(const std::string& token, AuthResultCallback callback);

 private:
  void SendRequest(const std::string& method,
                   const std::string& path,
                   const std::string& body,
                   const std::string& token,
                   base::OnceCallback<void(HttpResponse)> callback);
  void OnAuthResponse(AuthResultCallback callback, HttpResponse response);
  void OnSessionResponse(AuthResultCallback callback, HttpResponse response);
  void OnNoContentResponse(AuthResultCallback callback, HttpResponse response);

  raw_ptr<HttpTransport> transport_;
  std::string base_url_;
  // 必须是最后一个成员。
  base::WeakPtrFactory<AuthClient> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_AUTH_AUTH_CLIENT_H_
