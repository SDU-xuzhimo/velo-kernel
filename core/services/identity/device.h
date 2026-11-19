// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_SERVICES_IDENTITY_DEVICE_H_
#define VELO_CORE_SERVICES_IDENTITY_DEVICE_H_

#include <string>

namespace velo {

// 一个 App 安装实例的身份，不随登录态清除，也不能单独用于认证。
struct Device {
  std::string id;
  std::string name;
  std::string platform;
};

}  // namespace velo

#endif  // VELO_CORE_SERVICES_IDENTITY_DEVICE_H_
