// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_CONTENT_CONTENT_CLIENT_H_
#define VELO_CORE_CHROMIUM_CONTENT_CONTENT_CLIENT_H_

#include <string>
#include <string_view>

#include "content/public/common/content_client.h"

namespace base {
class RefCountedMemory;
}
namespace gfx {
class Image;
}

namespace velo {

// ContentClient that serves Blink/content resources from the shared
// ui::ResourceBundle. The default ContentClient returns null for data
// resources, which leaves Blink's UA stylesheet empty and breaks page layout.
class VeloContentClient : public content::ContentClient {
 public:
  VeloContentClient();
  VeloContentClient(const VeloContentClient&) = delete;
  VeloContentClient& operator=(const VeloContentClient&) = delete;
  ~VeloContentClient() override;

  // content::ContentClient:
  std::u16string GetLocalizedString(int message_id) override;
  std::string_view GetDataResource(
      int resource_id,
      ui::ResourceScaleFactor scale_factor) override;
  base::RefCountedMemory* GetDataResourceBytes(int resource_id) override;
  std::string GetDataResourceString(int resource_id) override;
  gfx::Image& GetNativeImageNamed(int resource_id) override;
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_CONTENT_CONTENT_CLIENT_H_
