// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/embedder/browser_main_parts.h"

#include <memory>

#include "base/logging.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/user_agent/user_agent_metadata.h"
#include "velo/platform/android/embedder/browser_context.h"
#include "velo/platform/android/embedder/devtools_manager_delegate.h"
#include "velo/platform/android/embedder/mobile_settings.h"
#include "velo/core/chromium/content/web_contents_delegate.h"

namespace velo {

VeloBrowserMainParts::VeloBrowserMainParts() = default;
VeloBrowserMainParts::~VeloBrowserMainParts() = default;

int VeloBrowserMainParts::PreMainMessageLoopRun() {
  LOG(INFO) << "[velo.chromium] BrowserMainParts::PreMainMessageLoopRun";
  StartVeloDevToolsServer(GetBrowserContext());
  return 0;
}

VeloBrowserContext* VeloBrowserMainParts::GetBrowserContext() {
  if (!browser_context_) {
    browser_context_ = std::make_unique<VeloBrowserContext>();
  }
  return browser_context_.get();
}

content::WebContents* VeloBrowserMainParts::GetOrCreateWebContents() {
  if (!web_contents_) {
    content::WebContents::CreateParams params(GetBrowserContext());
    web_contents_ = content::WebContents::Create(params);
    web_contents_delegate_ = std::make_unique<VeloWebContentsDelegate>();
    web_contents_->SetDelegate(web_contents_delegate_.get());
    web_contents_->SetUserAgentOverride(
        blink::UserAgentOverride::UserAgentOnly(BuildVeloUserAgent()),
        /*override_in_new_tabs=*/true);
    LOG(INFO) << "[velo.chromium] WebContents created; UA="
              << BuildVeloUserAgent();
  }
  return web_contents_.get();
}

}  // namespace velo
