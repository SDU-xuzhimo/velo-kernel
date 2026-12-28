// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_EMBEDDER_CONTENT_BROWSER_CLIENT_H_
#define VELO_PLATFORM_ANDROID_EMBEDDER_CONTENT_BROWSER_CLIENT_H_

#include <memory>

#include "content/public/browser/content_browser_client.h"

namespace velo {

class VeloBrowserMainParts;

// Minimal ContentBrowserClient. The only required override for booting is
// CreateBrowserMainParts(): the base implementation returns nullptr.
class VeloContentBrowserClient : public content::ContentBrowserClient {
 public:
  VeloContentBrowserClient();
  VeloContentBrowserClient(const VeloContentBrowserClient&) = delete;
  VeloContentBrowserClient& operator=(const VeloContentBrowserClient&) = delete;
  ~VeloContentBrowserClient() override;

  // content::ContentBrowserClient:
  std::unique_ptr<content::BrowserMainParts> CreateBrowserMainParts(
      bool is_integration_test) override;
  std::unique_ptr<content::DevToolsManagerDelegate>
  CreateDevToolsManagerDelegate() override;
  bool ShouldAnimateBackForwardTransitions() override;
  void OverrideWebPreferences(content::WebContents* web_contents,
                              content::SiteInstance& main_frame_site,
                              blink::web_pref::WebPreferences* prefs) override;

  // The BrowserMainParts owned by the browser; used by the JNI bridge to create
  // the WebContents. Null until CreateBrowserMainParts() has run.
  static VeloBrowserMainParts* GetBrowserMainParts();
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_EMBEDDER_CONTENT_BROWSER_CLIENT_H_
