// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_ANDROID_VELO_BROWSER_MAIN_PARTS_H_
#define VELO_ANDROID_VELO_BROWSER_MAIN_PARTS_H_

#include <memory>

#include "content/public/browser/browser_main_parts.h"

namespace content {
class WebContents;
}

namespace velo {

class VeloBrowserContext;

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
  std::unique_ptr<content::WebContents> web_contents_;
};

}  // namespace velo

#endif  // VELO_ANDROID_VELO_BROWSER_MAIN_PARTS_H_
