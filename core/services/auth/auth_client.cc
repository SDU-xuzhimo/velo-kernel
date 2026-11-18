// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/services/auth/auth_client.h"

#include <optional>
#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/stringprintf.h"
#include "base/values.h"

namespace velo {

AuthSession::AuthSession() = default;
AuthSession::AuthSession(const AuthSession&) = default;
AuthSession& AuthSession::operator=(const AuthSession&) = default;
AuthSession::~AuthSession() = default;

AuthResult::AuthResult() = default;
AuthResult::AuthResult(const AuthResult&) = default;
AuthResult& AuthResult::operator=(const AuthResult&) = default;
AuthResult::~AuthResult() = default;

namespace {

constexpr int kMaxErrorBodyDepth = 64;

bool IsSuccess(int status_code) {
  return status_code >= 200 && status_code < 300;
}

std::string TrimTrailingSlash(std::string url) {
  while (!url.empty() && url.back() == '/') {
    url.pop_back();
  }
  return url;
}

bool ParseUser(const base::Value::Dict& dict, User* user) {
  const std::string* id = dict.FindString("id");
  const std::string* username = dict.FindString("username");
  if (!id || !username) {
    return false;
  }
  user->id = *id;
  user->username = *username;
  const std::string* display_name = dict.FindString("display_name");
  user->display_name = display_name ? *display_name : std::string();
  return true;
}

bool ParseAuthSession(const base::Value::Dict& dict, AuthSession* session) {
  const std::string* id = dict.FindString("id");
  const std::string* token = dict.FindString("token");
  const std::optional<double> expires_at = dict.FindDouble("expires_at");
  const std::optional<double> absolute_expires_at =
      dict.FindDouble("absolute_expires_at");
  if (!id || !token || token->empty() || !expires_at || !absolute_expires_at) {
    return false;
  }
  session->id = *id;
  session->token = *token;
  session->expires_at_ms = static_cast<int64_t>(*expires_at);
  session->absolute_expires_at_ms = static_cast<int64_t>(*absolute_expires_at);
  return true;
}

bool ParseSessionInfo(const base::Value::Dict& dict, AuthSession* session) {
  const std::string* id = dict.FindString("id");
  const std::optional<double> expires_at = dict.FindDouble("expires_at");
  const std::optional<double> absolute_expires_at =
      dict.FindDouble("absolute_expires_at");
  if (!id || !expires_at || !absolute_expires_at) {
    return false;
  }
  session->id = *id;
  session->expires_at_ms = static_cast<int64_t>(*expires_at);
  session->absolute_expires_at_ms = static_cast<int64_t>(*absolute_expires_at);
  return true;
}

void FillNetworkError(const HttpResponse& response, AuthResult* result) {
  result->net_error = response.net_error;
  result->error_code = "network_error";
  result->error_message = "Network request failed";
}

// 解析服务端统一错误体 { "error": { "code", "message" } }。
void FillHttpError(const HttpResponse& response, AuthResult* result) {
  result->status_code = response.status_code;
  result->error_code = "http_error";
  result->error_message =
      base::StringPrintf("HTTP %d", response.status_code);
  std::optional<base::Value::Dict> root = base::JSONReader::ReadDict(
      response.body, base::JSON_PARSE_RFC, kMaxErrorBodyDepth);
  if (!root) {
    return;
  }
  const base::Value::Dict* error = root->FindDict("error");
  if (!error) {
    return;
  }
  if (const std::string* code = error->FindString("code")) {
    result->error_code = *code;
  }
  if (const std::string* message = error->FindString("message")) {
    result->error_message = *message;
  }
}

void FillInvalidResponse(AuthResult* result) {
  result->error_code = "invalid_response";
  result->error_message = "Malformed server response";
}

std::string BuildAuthBody(const std::string& username,
                          const std::string& password,
                          const Device& device) {
  base::Value::Dict device_dict;
  device_dict.Set("id", device.id);
  device_dict.Set("name", device.name);
  device_dict.Set("platform", device.platform);

  base::Value::Dict body;
  body.Set("username", username);
  body.Set("password", password);
  body.Set("device", std::move(device_dict));

  std::optional<std::string> json = base::WriteJson(body);
  return json ? *json : std::string();
}

void RunAuthResult(AuthResultCallback callback, AuthResult result) {
  std::move(callback).Run(std::move(result));
}

}  // namespace

AuthClient::AuthClient(HttpTransport* transport, std::string base_url)
    : transport_(transport), base_url_(TrimTrailingSlash(std::move(base_url))) {}

AuthClient::~AuthClient() = default;

void AuthClient::Register(const std::string& username,
                          const std::string& password,
                          const Device& device,
                          AuthResultCallback callback) {
  SendRequest(
      "POST", "/auth/register", BuildAuthBody(username, password, device), "",
      base::BindOnce(&AuthClient::OnAuthResponse, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void AuthClient::Login(const std::string& username,
                       const std::string& password,
                       const Device& device,
                       AuthResultCallback callback) {
  SendRequest(
      "POST", "/auth/login", BuildAuthBody(username, password, device), "",
      base::BindOnce(&AuthClient::OnAuthResponse, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void AuthClient::ValidateSession(const std::string& token,
                                 AuthResultCallback callback) {
  SendRequest(
      "GET", "/auth/session", "", token,
      base::BindOnce(&AuthClient::OnSessionResponse, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void AuthClient::Logout(const std::string& token, AuthResultCallback callback) {
  SendRequest(
      "POST", "/auth/logout", "", token,
      base::BindOnce(&AuthClient::OnNoContentResponse,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void AuthClient::SendRequest(const std::string& method,
                             const std::string& path,
                             const std::string& body,
                             const std::string& token,
                             base::OnceCallback<void(HttpResponse)> callback) {
  if (!transport_) {
    HttpResponse response;
    response.net_error = -1;
    std::move(callback).Run(std::move(response));
    return;
  }

  HttpRequest request;
  request.method = method;
  request.url = base_url_ + path;
  request.body = body;
  request.follow_redirects = false;
  request.headers["Accept"] = "application/json";
  if (!body.empty()) {
    request.headers["Content-Type"] = "application/json";
  }
  if (!token.empty()) {
    request.headers["Authorization"] = "Bearer " + token;
  }
  transport_->Send(std::move(request), std::move(callback));
}

void AuthClient::OnAuthResponse(AuthResultCallback callback,
                                HttpResponse response) {
  AuthResult result;
  if (response.net_error != 0) {
    FillNetworkError(response, &result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }
  result.status_code = response.status_code;
  if (!IsSuccess(response.status_code)) {
    FillHttpError(response, &result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }

  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  const base::Value::Dict* user = root ? root->FindDict("user") : nullptr;
  const base::Value::Dict* session =
      root ? root->FindDict("session") : nullptr;
  if (!user || !session || !ParseUser(*user, &result.user) ||
      !ParseAuthSession(*session, &result.session)) {
    FillInvalidResponse(&result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }

  result.ok = true;
  RunAuthResult(std::move(callback), std::move(result));
}

void AuthClient::OnSessionResponse(AuthResultCallback callback,
                                   HttpResponse response) {
  AuthResult result;
  if (response.net_error != 0) {
    FillNetworkError(response, &result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }
  result.status_code = response.status_code;
  if (!IsSuccess(response.status_code)) {
    FillHttpError(response, &result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }

  std::optional<base::Value::Dict> root =
      base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
  const base::Value::Dict* user = root ? root->FindDict("user") : nullptr;
  const base::Value::Dict* session =
      root ? root->FindDict("session") : nullptr;
  if (!user || !session || !ParseUser(*user, &result.user) ||
      !ParseSessionInfo(*session, &result.session)) {
    FillInvalidResponse(&result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }

  result.ok = true;
  RunAuthResult(std::move(callback), std::move(result));
}

void AuthClient::OnNoContentResponse(AuthResultCallback callback,
                                     HttpResponse response) {
  AuthResult result;
  if (response.net_error != 0) {
    FillNetworkError(response, &result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }
  result.status_code = response.status_code;
  if (!IsSuccess(response.status_code)) {
    FillHttpError(response, &result);
    RunAuthResult(std::move(callback), std::move(result));
    return;
  }
  result.ok = true;
  RunAuthResult(std::move(callback), std::move(result));
}

}  // namespace velo
