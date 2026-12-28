// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_APP_RUNTIME_VELO_RUNTIME_CONFIG_H_
#define VELO_APP_RUNTIME_VELO_RUNTIME_CONFIG_H_

#include <string>

#include "base/files/file_path.h"

namespace velo {

// Platform-neutral runtime configuration. Platform runtime factories translate
// OS-specific paths, command-line switches, or Java parameters into this.
struct VeloRuntimeConfig {
  VeloRuntimeConfig();
  VeloRuntimeConfig(const VeloRuntimeConfig&);
  VeloRuntimeConfig& operator=(const VeloRuntimeConfig&);
  VeloRuntimeConfig(VeloRuntimeConfig&&);
  VeloRuntimeConfig& operator=(VeloRuntimeConfig&&);
  ~VeloRuntimeConfig();

  std::string base_url;
  std::string signaling_url;
  std::string room_id = "room-main";
  std::string app_version;
  std::string platform_name;
  base::FilePath data_dir;
  base::FilePath download_cache_dir;
};

}  // namespace velo

#endif  // VELO_APP_RUNTIME_VELO_RUNTIME_CONFIG_H_
