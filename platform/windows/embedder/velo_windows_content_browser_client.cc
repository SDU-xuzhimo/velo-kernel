// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/embedder/velo_windows_content_browser_client.h"

#include <memory>
#include <string>

#include "base/i18n/rtl.h"
#include "components/embedder_support/user_agent_utils.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/devtools_manager_delegate.h"
#include "velo/platform/windows/embedder/velo_windows_browser_context.h"
#include "velo/platform/windows/embedder/velo_windows_browser_main_parts.h"

namespace velo::windows {

namespace {

VeloWindowsBrowserMainParts* g_browser_main_parts = nullptr;

class VeloWindowsDevToolsManagerDelegate
    : public content::DevToolsManagerDelegate {
 public:
  VeloWindowsDevToolsManagerDelegate() = default;
  VeloWindowsDevToolsManagerDelegate(
      const VeloWindowsDevToolsManagerDelegate&) = delete;
  VeloWindowsDevToolsManagerDelegate& operator=(
      const VeloWindowsDevToolsManagerDelegate&) = delete;
  ~VeloWindowsDevToolsManagerDelegate() override = default;

  // content::DevToolsManagerDelegate:
  content::BrowserContext* GetDefaultBrowserContext() override {
    VeloWindowsBrowserMainParts* parts =
        VeloWindowsContentBrowserClient::GetBrowserMainParts();
    return parts ? parts->browser_context() : nullptr;
  }
  std::string GetDiscoveryPageHTML() override { return std::string(); }
  bool HasBundledFrontendResources() override { return false; }
};

}  // namespace

VeloWindowsContentBrowserClient::VeloWindowsContentBrowserClient() = default;
VeloWindowsContentBrowserClient::~VeloWindowsContentBrowserClient() = default;

std::unique_ptr<content::BrowserMainParts>
VeloWindowsContentBrowserClient::CreateBrowserMainParts(
    bool /*is_integration_test*/) {
  auto parts = std::make_unique<VeloWindowsBrowserMainParts>();
  browser_main_parts_ = parts.get();
  g_browser_main_parts = parts.get();
  return parts;
}

// static
VeloWindowsBrowserMainParts*
VeloWindowsContentBrowserClient::GetBrowserMainParts() {
  return g_browser_main_parts;
}

std::unique_ptr<content::DevToolsManagerDelegate>
VeloWindowsContentBrowserClient::CreateDevToolsManagerDelegate() {
  return std::make_unique<VeloWindowsDevToolsManagerDelegate>();
}

std::string VeloWindowsContentBrowserClient::GetUserAgent() {
  return embedder_support::GetUserAgent();
}

blink::UserAgentMetadata
VeloWindowsContentBrowserClient::GetUserAgentMetadata() {
  return embedder_support::GetUserAgentMetadata();
}

std::string VeloWindowsContentBrowserClient::GetApplicationLocale() {
  return base::i18n::GetConfiguredLocale();
}

}  // namespace velo::windows
