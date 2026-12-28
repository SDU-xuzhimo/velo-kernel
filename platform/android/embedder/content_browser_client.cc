// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/embedder/content_browser_client.h"

#include "velo/platform/android/embedder/browser_main_parts.h"
#include "velo/platform/android/embedder/devtools_manager_delegate.h"
#include "velo/platform/android/embedder/mobile_settings.h"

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

bool VeloContentBrowserClient::ShouldAnimateBackForwardTransitions() {
  // 最小 embedder 的 RenderWidgetHostView 不走 back-forward 转场所需路径，
  // 截图会触发 CHECK(using_browser_compositor_)。先关闭转场动画。
  return false;
}

void VeloContentBrowserClient::OverrideWebPreferences(
    content::WebContents* web_contents,
    content::SiteInstance& main_frame_site,
    blink::web_pref::WebPreferences* prefs) {
  ApplyVeloMobileWebPreferences(prefs);
}

}  // namespace velo
