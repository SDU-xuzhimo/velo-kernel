// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/android/velo_browser_main_parts.h"

#include <memory>

#include "base/logging.h"
#include "content/public/browser/web_contents.h"
#include "velo/android/velo_browser_context.h"
#include "velo/android/velo_devtools_manager_delegate.h"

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
    LOG(INFO) << "[velo.chromium] WebContents created";
  }
  return web_contents_.get();
}

}  // namespace velo
