// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_EMBEDDER_WEB_CONTENTS_DELEGATE_H_
#define VELO_CORE_CHROMIUM_EMBEDDER_WEB_CONTENTS_DELEGATE_H_

#include <memory>

#include "content/public/browser/web_contents_delegate.h"

class GURL;

namespace velo {

// 单 WebContents 的最小 delegate：把新窗口/新标签请求都收敛到当前页导航，
// 让 H5 页面里的链接（包括 target="_blank"）可以正常跳转。
class VeloWebContentsDelegate : public content::WebContentsDelegate {
 public:
  VeloWebContentsDelegate();
  VeloWebContentsDelegate(const VeloWebContentsDelegate&) = delete;
  VeloWebContentsDelegate& operator=(const VeloWebContentsDelegate&) = delete;
  ~VeloWebContentsDelegate() override;

  // content::WebContentsDelegate:
  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;
  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override;
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_EMBEDDER_WEB_CONTENTS_DELEGATE_H_
