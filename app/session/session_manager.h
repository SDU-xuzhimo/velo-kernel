// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_APP_SESSION_SESSION_MANAGER_H_
#define VELO_APP_SESSION_SESSION_MANAGER_H_

#include <cstdint>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "velo/core/services/auth/auth_client.h"
#include "velo/core/services/auth/token_store.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/identity/device.h"
#include "velo/core/services/identity/user.h"
#include "velo/core/services/signaling/session_provider.h"

namespace velo {

enum class AuthState {
  kLoggedOut,
  kAuthenticating,
  kRestoring,
  kPasswordChangeRequired,
  kLoggedIn,
  kNetworkUnavailable,
  kLoggingOut,
};

// 客户端登录态的唯一管理者：协调 AuthClient、TokenStore 与状态事件。
// 运行在其所属 Sequence 上；回调通过 WeakPtr 防止悬挂。
class SessionManager : public SessionProvider {
 public:
  class Observer {
   public:
    virtual ~Observer() = default;
    virtual void OnAuthStateChanged(AuthState state) = 0;
  };

  SessionManager(AuthClient* auth_client,
                 TokenStore* token_store,
                 EventDispatcher* dispatcher);
  SessionManager(const SessionManager&) = delete;
  SessionManager& operator=(const SessionManager&) = delete;
  ~SessionManager() override;

  void Restore();
  void Login(const std::string& username,
             const std::string& password,
             const Device& device);
  void Register(const std::string& username,
                const std::string& password,
                const Device& device);
  void Logout();
  // A5：多设备会话与改密。
  void LoadSessions();
  void RevokeSession(const std::string& session_id);
  void LogoutAll();
  void ChangePassword(const std::string& old_password,
                      const std::string& new_password);
  void UpdateProfile(const std::string& display_name,
                     const std::string& avatar_file_id);
  // HTTP 401 / WS 4001 统一入口；重复调用会合并为一次。
  void OnUnauthorized() override;

  void set_observer(Observer* observer) { observer_ = observer; }

  AuthState state() const { return state_; }
  std::string GetStateString() const;
  const User& user() const override;

  // SessionProvider:
  bool IsLoggedIn() const override;
  // 仅供 native 信令层使用；不要暴露给 Java/Renderer。
  const std::string& session_token() const override;
  const Device& device() const override;

 private:
  void SetState(AuthState state);
  void EmitUser();
  void EmitError(const std::string& code, const std::string& message);

  void OnAuthResult(uint64_t attempt,
                    Device device,
                    AuthResult result);
  void OnSessionSaved(uint64_t attempt, StoredSession stored, bool saved);
  void OnRestoreLoaded(uint64_t attempt,
                       std::optional<StoredSession> stored);
  void OnRestoreValidated(uint64_t attempt,
                          StoredSession stored,
                          AuthResult result);
  void OnCleared(uint64_t attempt);
  void OnUnauthorizedCleared(uint64_t attempt);
  void OnSessionsResult(uint64_t attempt, SessionsResult result);
  void OnSessionRevoked(uint64_t attempt,
                        std::string session_id,
                        AuthResult result);
  void OnPasswordChanged(uint64_t attempt, AuthResult result);
  void OnProfileUpdated(uint64_t attempt, AuthResult result);
  void OnLogoutBestEffort(AuthResult result);

  raw_ptr<AuthClient> auth_client_;
  raw_ptr<TokenStore> token_store_;
  raw_ptr<EventDispatcher> dispatcher_;

  AuthState state_ = AuthState::kLoggedOut;
  User user_;
  StoredSession session_;
  uint64_t attempt_ = 0;
  bool unauthorized_in_progress_ = false;
  raw_ptr<Observer> observer_ = nullptr;

  // 必须是最后一个成员。
  base::WeakPtrFactory<SessionManager> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_APP_SESSION_SESSION_MANAGER_H_
