// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_SIGNALING_SESSION_PROVIDER_H_
#define VELO_CORE_SERVICES_SIGNALING_SESSION_PROVIDER_H_

#include <string>

#include "velo/core/services/identity/device.h"
#include "velo/core/services/identity/user.h"

namespace velo {

// Signaling 只通过该接口读取登录态，不直接依赖 app/session。
class SessionProvider {
 public:
  virtual ~SessionProvider() = default;

  virtual bool IsLoggedIn() const = 0;
  virtual const std::string& session_token() const = 0;
  virtual const Device& device() const = 0;
  virtual const User& user() const = 0;
  virtual void OnUnauthorized() = 0;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_SIGNALING_SESSION_PROVIDER_H_
