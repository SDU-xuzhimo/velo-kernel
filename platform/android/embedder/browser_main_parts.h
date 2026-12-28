// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_EMBEDDER_BROWSER_MAIN_PARTS_H_
#define VELO_PLATFORM_ANDROID_EMBEDDER_BROWSER_MAIN_PARTS_H_

#include <memory>

#include "content/public/browser/browser_main_parts.h"

namespace content {
class WebContents;
}

namespace velo {

class VeloBrowserContext;
class VeloWebContentsDelegate;

class VeloBrowserMainParts : public content::BrowserMainParts {
 public:
  VeloBrowserMainParts();
  VeloBrowserMainParts(const VeloBrowserMainParts&) = delete;
  VeloBrowserMainParts& operator=(const VeloBrowserMainParts&) = delete;
  ~VeloBrowserMainParts() override;

  // content::BrowserMainParts:
  int PreMainMessageLoopRun() override;

  VeloBrowserContext* GetBrowserContext();
  // Lazily creates the single WebContents used by the bubble UI.
  content::WebContents* GetOrCreateWebContents();

 private:
  std::unique_ptr<VeloBrowserContext> browser_context_;
  // 必须在 web_contents_ 之前声明：析构时 delegate 比 WebContents 晚销毁。
  std::unique_ptr<VeloWebContentsDelegate> web_contents_delegate_;
  std::unique_ptr<content::WebContents> web_contents_;
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_EMBEDDER_BROWSER_MAIN_PARTS_H_
