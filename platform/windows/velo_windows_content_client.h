// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_CONTENT_CLIENT_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_CONTENT_CLIENT_H_

#include <string>
#include <string_view>

#include "content/public/common/content_client.h"

namespace velo::windows {

class VeloWindowsContentClient : public content::ContentClient {
 public:
  VeloWindowsContentClient();
  VeloWindowsContentClient(const VeloWindowsContentClient&) = delete;
  VeloWindowsContentClient& operator=(const VeloWindowsContentClient&) = delete;
  ~VeloWindowsContentClient() override;

  // content::ContentClient:
  std::u16string GetLocalizedString(int message_id) override;
  std::string_view GetDataResource(
      int resource_id,
      ui::ResourceScaleFactor scale_factor) override;
  base::RefCountedMemory* GetDataResourceBytes(int resource_id) override;
  std::string GetDataResourceString(int resource_id) override;
  gfx::Image& GetNativeImageNamed(int resource_id) override;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_CONTENT_CLIENT_H_
