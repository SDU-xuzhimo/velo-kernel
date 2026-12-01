// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/app/session/session_manager.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/time/time.h"
#include "base/values.h"

namespace velo {

namespace {

std::string WriteJson(const base::Value::Dict& dict) {
  std::optional<std::string> json = base::WriteJson(dict);
  return json ? *json : std::string("{}");
}

bool IsTransientError(const AuthResult& result) {
  return result.error_code == "network_error" || result.status_code >= 500;
}

AuthState StateForUser(const User& user) {
  return user.password_change_required ? AuthState::kPasswordChangeRequired
                                       : AuthState::kLoggedIn;
}

bool IsOfflineSessionUsable(const StoredSession& stored) {
  if (stored.token.empty() || stored.user.id.empty()) {
    return false;
  }
  const int64_t now_ms = base::Time::Now().InMillisecondsSinceUnixEpoch();
  if (stored.expires_at_ms > 0 && now_ms >= stored.expires_at_ms) {
    return false;
  }
  if (stored.absolute_expires_at_ms > 0 &&
      now_ms >= stored.absolute_expires_at_ms) {
    return false;
  }
  return true;
}

}  // namespace

SessionManager::SessionManager(AuthClient* auth_client,
                               TokenStore* token_store,
                               EventDispatcher* dispatcher)
    : auth_client_(auth_client),
      token_store_(token_store),
      dispatcher_(dispatcher) {}

SessionManager::~SessionManager() = default;

bool SessionManager::IsLoggedIn() const {
  return state_ == AuthState::kLoggedIn;
}

const std::string& SessionManager::session_token() const {
  return session_.token;
}

const Device& SessionManager::device() const {
  return session_.device;
}

const User& SessionManager::user() const {
  return user_;
}

std::string SessionManager::GetStateString() const {
  switch (state_) {
    case AuthState::kLoggedOut:
      return "logged_out";
    case AuthState::kAuthenticating:
      return "authenticating";
    case AuthState::kRestoring:
      return "restoring";
    case AuthState::kPasswordChangeRequired:
      return "password_change_required";
    case AuthState::kLoggedIn:
      return "logged_in";
    case AuthState::kNetworkUnavailable:
      return "network_unavailable";
    case AuthState::kLoggingOut:
      return "logging_out";
  }
  return "logged_out";
}

void SessionManager::Restore() {
  if (state_ == AuthState::kLoggedIn ||
      state_ == AuthState::kPasswordChangeRequired ||
      state_ == AuthState::kAuthenticating ||
      state_ == AuthState::kRestoring ||
      state_ == AuthState::kLoggingOut) {
    return;
  }
  const uint64_t attempt = ++attempt_;
  SetState(AuthState::kRestoring);
  token_store_->Load(base::BindOnce(&SessionManager::OnRestoreLoaded,
                                    weak_factory_.GetWeakPtr(), attempt));
}

void SessionManager::Login(const std::string& username,
                           const std::string& password,
                           const Device& device) {
  if (state_ == AuthState::kAuthenticating ||
      state_ == AuthState::kRestoring ||
      state_ == AuthState::kLoggingOut) {
    return;
  }
  const uint64_t attempt = ++attempt_;
  SetState(AuthState::kAuthenticating);
  auth_client_->Login(username, password, device,
                      base::BindOnce(&SessionManager::OnAuthResult,
                                     weak_factory_.GetWeakPtr(), attempt,
                                     device));
}

void SessionManager::Register(const std::string& username,
                              const std::string& password,
                              const Device& device) {
  if (state_ == AuthState::kAuthenticating ||
      state_ == AuthState::kRestoring ||
      state_ == AuthState::kLoggingOut) {
    return;
  }
  const uint64_t attempt = ++attempt_;
  SetState(AuthState::kAuthenticating);
  auth_client_->Register(username, password, device,
                         base::BindOnce(&SessionManager::OnAuthResult,
                                        weak_factory_.GetWeakPtr(), attempt,
                                        device));
}

void SessionManager::LoadSessions() {
  if (!IsLoggedIn() || session_.token.empty()) {
    return;
  }
  const uint64_t attempt = ++attempt_;
  auth_client_->ListSessions(
      session_.token,
      base::BindOnce(&SessionManager::OnSessionsResult,
                     weak_factory_.GetWeakPtr(), attempt));
}

void SessionManager::RevokeSession(const std::string& session_id) {
  if (!IsLoggedIn() || session_.token.empty() || session_id.empty()) {
    return;
  }
  const uint64_t attempt = ++attempt_;
  auth_client_->RevokeSession(
      session_.token, session_id,
      base::BindOnce(&SessionManager::OnSessionRevoked,
                     weak_factory_.GetWeakPtr(), attempt, session_id));
}

void SessionManager::LogoutAll() {
  const uint64_t attempt = ++attempt_;
  SetState(AuthState::kLoggingOut);

  StoredSession current = session_;
  session_ = StoredSession();
  user_ = User();

  token_store_->Clear(base::BindOnce(&SessionManager::OnCleared,
                                     weak_factory_.GetWeakPtr(), attempt));
  if (!current.token.empty()) {
    auth_client_->LogoutAll(
        current.token,
        base::BindOnce(&SessionManager::OnLogoutBestEffort,
                       weak_factory_.GetWeakPtr()));
  }
}

void SessionManager::UpdateProfile(const std::string& display_name,
                                   const std::string& avatar_file_id) {
  if (state_ != AuthState::kLoggedIn || session_.token.empty()) {
    base::Value::Dict payload;
    payload.Set("code", "not_logged_in");
    payload.Set("message", "Not logged in");
    dispatcher_->Dispatch("auth.profile.error", WriteJson(payload));
    return;
  }
  const uint64_t attempt = ++attempt_;
  auth_client_->UpdateProfile(
      session_.token, display_name, avatar_file_id,
      base::BindOnce(&SessionManager::OnProfileUpdated,
                     weak_factory_.GetWeakPtr(), attempt));
}

void SessionManager::ChangePassword(const std::string& old_password,
                                    const std::string& new_password) {
  if ((state_ != AuthState::kLoggedIn &&
       state_ != AuthState::kPasswordChangeRequired) ||
      session_.token.empty() || old_password.empty() || new_password.empty()) {
    return;
  }
  const uint64_t attempt = ++attempt_;
  auth_client_->ChangePassword(
      session_.token, old_password, new_password,
      base::BindOnce(&SessionManager::OnPasswordChanged,
                     weak_factory_.GetWeakPtr(), attempt));
}

void SessionManager::Logout() {
  const uint64_t attempt = ++attempt_;
  SetState(AuthState::kLoggingOut);

  StoredSession current = session_;
  session_ = StoredSession();
  user_ = User();

  // 本地登出立即生效，不等待服务端响应。
  token_store_->Clear(base::BindOnce(&SessionManager::OnCleared,
                                     weak_factory_.GetWeakPtr(), attempt));
  if (!current.token.empty()) {
    auth_client_->Logout(
        current.token,
        base::BindOnce(&SessionManager::OnLogoutBestEffort,
                       weak_factory_.GetWeakPtr()));
  }
}

void SessionManager::OnUnauthorized() {
  if (unauthorized_in_progress_) {
    return;
  }
  unauthorized_in_progress_ = true;
  const uint64_t attempt = ++attempt_;
  session_ = StoredSession();
  user_ = User();
  token_store_->Clear(base::BindOnce(&SessionManager::OnUnauthorizedCleared,
                                     weak_factory_.GetWeakPtr(), attempt));
  SetState(AuthState::kLoggedOut);
  EmitError("session_invalid", "Session is no longer valid");
}

void SessionManager::OnAuthResult(uint64_t attempt,
                                  Device device,
                                  AuthResult result) {
  if (attempt != attempt_) {
    return;
  }
  if (!result.ok) {
    SetState(AuthState::kLoggedOut);
    EmitError(result.error_code, result.error_message);
    return;
  }

  StoredSession stored;
  stored.id = result.session.id;
  stored.token = result.session.token;
  stored.expires_at_ms = result.session.expires_at_ms;
  stored.absolute_expires_at_ms = result.session.absolute_expires_at_ms;
  stored.user = result.user;
  stored.device = std::move(device);

  session_ = stored;
  user_ = stored.user;
  token_store_->Save(
      stored,
      base::BindOnce(&SessionManager::OnSessionSaved,
                     weak_factory_.GetWeakPtr(), attempt, stored));
}

void SessionManager::OnSessionSaved(uint64_t attempt,
                                    StoredSession stored,
                                    bool saved) {
  if (attempt != attempt_) {
    return;
  }
  if (!saved) {
    session_ = StoredSession();
    user_ = User();
    SetState(AuthState::kLoggedOut);
    EmitError("storage_error", "Failed to persist session");
    return;
  }
  session_ = std::move(stored);
  user_ = session_.user;
  SetState(StateForUser(user_));
  EmitUser();
}

void SessionManager::OnRestoreLoaded(uint64_t attempt,
                                     std::optional<StoredSession> stored) {
  if (attempt != attempt_) {
    return;
  }
  if (!stored) {
    SetState(AuthState::kLoggedOut);
    return;
  }

  session_ = *stored;
  user_ = stored->user;
  auth_client_->ValidateSession(
      stored->token,
      base::BindOnce(&SessionManager::OnRestoreValidated,
                     weak_factory_.GetWeakPtr(), attempt, *stored));
}

void SessionManager::OnRestoreValidated(uint64_t attempt,
                                        StoredSession stored,
                                        AuthResult result) {
  if (attempt != attempt_) {
    return;
  }

  if (result.ok) {
    stored.id = result.session.id;
    stored.user = result.user;
    stored.expires_at_ms = result.session.expires_at_ms;
    stored.absolute_expires_at_ms = result.session.absolute_expires_at_ms;
    session_ = stored;
    user_ = stored.user;
    SetState(StateForUser(user_));
    EmitUser();
    // 更新本地缓存的过期时间/用户信息；失败不影响已确认的登录态。
    token_store_->Save(std::move(stored), base::BindOnce([](bool) {}));
    return;
  }

  if (IsTransientError(result)) {
    // 网络/服务端故障不等于登录失效：本地凭证未过期时进入离线登录态，
    // 允许客户端读取本地频道与消息；联网后由信令/后续重试恢复。
    if (IsOfflineSessionUsable(stored)) {
      session_ = stored;
      user_ = stored.user;
      SetState(StateForUser(user_));
      EmitUser();
      base::Value::Dict payload;
      payload.Set("code", result.error_code);
      payload.Set("message", result.error_message);
      dispatcher_->Dispatch("auth.offline", WriteJson(payload));
      return;
    }
    SetState(AuthState::kNetworkUnavailable);
    EmitError(result.error_code, result.error_message);
    return;
  }

  session_ = StoredSession();
  user_ = User();
  token_store_->Clear(base::BindOnce([] {}));
  SetState(AuthState::kLoggedOut);
  EmitError(result.error_code, result.error_message);
}

void SessionManager::OnCleared(uint64_t attempt) {
  if (attempt != attempt_) {
    return;
  }
  SetState(AuthState::kLoggedOut);
}

void SessionManager::OnUnauthorizedCleared(uint64_t attempt) {
  if (attempt != attempt_) {
    return;
  }
  unauthorized_in_progress_ = false;
}

void SessionManager::OnSessionsResult(uint64_t attempt,
                                      SessionsResult result) {
  if (attempt != attempt_) {
    return;
  }
  if (!result.ok) {
    base::Value::Dict payload;
    payload.Set("code", result.error_code);
    payload.Set("message", result.error_message);
    dispatcher_->Dispatch("auth.sessions.error", WriteJson(payload));
    return;
  }

  base::Value::List sessions;
  for (const SessionInfo& info : result.sessions) {
    base::Value::Dict item;
    item.Set("id", info.id);
    item.Set("device_id", info.device_id);
    item.Set("device_name", info.device_name);
    item.Set("platform", info.platform);
    item.Set("created_at", static_cast<double>(info.created_at_ms));
    item.Set("last_used_at", static_cast<double>(info.last_used_at_ms));
    item.Set("expires_at", static_cast<double>(info.expires_at_ms));
    item.Set("absolute_expires_at",
             static_cast<double>(info.absolute_expires_at_ms));
    item.Set("current", info.current);
    sessions.Append(std::move(item));
  }

  base::Value::Dict payload;
  payload.Set("sessions", std::move(sessions));
  dispatcher_->Dispatch("auth.sessions", WriteJson(payload));
}

void SessionManager::OnSessionRevoked(uint64_t attempt,
                                      std::string session_id,
                                      AuthResult result) {
  if (attempt != attempt_) {
    return;
  }
  if (!result.ok) {
    base::Value::Dict payload;
    payload.Set("code", result.error_code);
    payload.Set("message", result.error_message);
    dispatcher_->Dispatch("auth.sessions.error", WriteJson(payload));
    return;
  }

  base::Value::Dict payload;
  payload.Set("id", session_id);
  dispatcher_->Dispatch("auth.session.revoked", WriteJson(payload));

  if (session_id == session_.id) {
    OnUnauthorized();
  } else {
    LoadSessions();
  }
}

void SessionManager::OnProfileUpdated(uint64_t attempt, AuthResult result) {
  if (attempt != attempt_) {
    return;
  }
  if (!result.ok) {
    base::Value::Dict payload;
    payload.Set("code", result.error_code);
    payload.Set("message", result.error_message);
    dispatcher_->Dispatch("auth.profile.error", WriteJson(payload));
    return;
  }
  user_ = result.user;
  session_.user = user_;
  token_store_->Save(session_, base::BindOnce([](bool) {}));
  EmitUser();
  dispatcher_->Dispatch("auth.profile.updated", "{}");
}

void SessionManager::OnPasswordChanged(uint64_t attempt, AuthResult result) {
  if (attempt != attempt_) {
    return;
  }
  if (!result.ok) {
    base::Value::Dict payload;
    payload.Set("code", result.error_code);
    payload.Set("message", result.error_message);
    dispatcher_->Dispatch("auth.password.error", WriteJson(payload));
    return;
  }
  user_.password_change_required = false;
  session_.user = user_;
  token_store_->Save(session_, base::BindOnce([](bool) {}));
  SetState(AuthState::kLoggedIn);
  EmitUser();
  dispatcher_->Dispatch("auth.password.changed", "{}");
  LoadSessions();
}

void SessionManager::OnLogoutBestEffort(AuthResult /*result*/) {
  // 本地已登出；服务端吊销失败只记录，不回滚本地状态。
}

void SessionManager::SetState(AuthState state) {
  state_ = state;
  base::Value::Dict payload;
  payload.Set("state", GetStateString());
  payload.Set("attempt", static_cast<double>(attempt_));
  dispatcher_->Dispatch("auth.state", WriteJson(payload));
  if (observer_) {
    observer_->OnAuthStateChanged(state_);
  }
}

void SessionManager::EmitUser() {
  base::Value::Dict payload;
  payload.Set("id", user_.id);
  payload.Set("username", user_.username);
  payload.Set("display_name", user_.display_name);
  payload.Set("avatar_file_id", user_.avatar_file_id);
  payload.Set("password_change_required", user_.password_change_required);
  dispatcher_->Dispatch("auth.user", WriteJson(payload));
}

void SessionManager::EmitError(const std::string& code,
                               const std::string& message) {
  base::Value::Dict payload;
  payload.Set("code", code);
  payload.Set("message", message);
  dispatcher_->Dispatch("auth.error", WriteJson(payload));
}

}  // namespace velo
