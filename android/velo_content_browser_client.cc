// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/android/velo_content_browser_client.h"

#include "velo/android/velo_browser_main_parts.h"
#include "velo/android/velo_devtools_manager_delegate.h"

namespace velo {

namespace {
VeloBrowserMainParts* g_browser_main_parts = nullptr;
}  // namespace

VeloContentBrowserClient::VeloContentBrowserClient() = default;
VeloContentBrowserClient::~VeloContentBrowserClient() = default;

std::unique_ptr<content::BrowserMainParts>
VeloContentBrowserClient::CreateBrowserMainParts(
    bool /*is_integration_test*/) {
  auto parts = std::make_unique<VeloBrowserMainParts>();
  g_browser_main_parts = parts.get();
  return parts;
}

// static
VeloBrowserMainParts* VeloContentBrowserClient::GetBrowserMainParts() {
  return g_browser_main_parts;
}

std::unique_ptr<content::DevToolsManagerDelegate>
VeloContentBrowserClient::CreateDevToolsManagerDelegate() {
  return std::make_unique<VeloDevToolsManagerDelegate>();
}

}  // namespace velo
