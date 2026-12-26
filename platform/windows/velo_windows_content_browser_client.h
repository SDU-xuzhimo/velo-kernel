// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_CONTENT_BROWSER_CLIENT_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_CONTENT_BROWSER_CLIENT_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "content/public/browser/content_browser_client.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"

namespace velo::windows {

class VeloWindowsBrowserMainParts;

class VeloWindowsContentBrowserClient : public content::ContentBrowserClient {
 public:
  VeloWindowsContentBrowserClient();
  VeloWindowsContentBrowserClient(const VeloWindowsContentBrowserClient&) =
      delete;
  VeloWindowsContentBrowserClient& operator=(
      const VeloWindowsContentBrowserClient&) = delete;
  ~VeloWindowsContentBrowserClient() override;

  // content::ContentBrowserClient:
  std::unique_ptr<content::BrowserMainParts> CreateBrowserMainParts(
      bool is_integration_test) override;
  std::unique_ptr<content::DevToolsManagerDelegate>
  CreateDevToolsManagerDelegate() override;
  std::string GetUserAgent() override;
  blink::UserAgentMetadata GetUserAgentMetadata() override;
  std::string GetApplicationLocale() override;

  static VeloWindowsBrowserMainParts* GetBrowserMainParts();

 private:
  raw_ptr<VeloWindowsBrowserMainParts> browser_main_parts_ = nullptr;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_CONTENT_BROWSER_CLIENT_H_
