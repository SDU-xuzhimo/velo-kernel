// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/embedder/web_contents_delegate.h"

#include <utility>

#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace velo {

VeloWebContentsDelegate::VeloWebContentsDelegate() = default;
VeloWebContentsDelegate::~VeloWebContentsDelegate() = default;

content::WebContents* VeloWebContentsDelegate::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  if (!source || params.disposition == WindowOpenDisposition::IGNORE_ACTION) {
    return nullptr;
  }

  LOG(INFO) << "[velo.chromium] OpenURLFromTab url=" << params.url.spec()
            << " disposition=" << static_cast<int>(params.disposition);

  // 单 WebContents：所有 disposition 都在当前页打开。
  base::WeakPtr<content::NavigationHandle> handle =
      source->GetController().LoadURLWithParams(
          content::NavigationController::LoadURLParams(params));
  if (navigation_handle_callback && handle) {
    std::move(navigation_handle_callback).Run(*handle);
  }
  return source;
}

content::WebContents* VeloWebContentsDelegate::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  if (!source) {
    return nullptr;
  }

  LOG(INFO) << "[velo.chromium] AddNewContents url=" << target_url.spec()
            << " disposition=" << static_cast<int>(disposition);

  // 不创建新窗口：丢弃 new_contents，把目标 URL 在当前页打开。
  // （new_contents 在本函数返回时销毁，等价于取消弹窗。）
  if (target_url.is_valid()) {
    content::OpenURLParams params(target_url, content::Referrer(),
                                  WindowOpenDisposition::CURRENT_TAB,
                                  ui::PAGE_TRANSITION_LINK,
                                  /*is_renderer_initiated=*/true);
    // renderer-initiated 导航必须带 initiator_origin，否则 NavigationController
    // 会 DCHECK。
    if (content::RenderFrameHost* main_frame = source->GetPrimaryMainFrame()) {
      params.initiator_origin = main_frame->GetLastCommittedOrigin();
    }
    source->GetController().LoadURLWithParams(
        content::NavigationController::LoadURLParams(params));
  }
  if (was_blocked) {
    *was_blocked = false;
  }
  return source;
}

}  // namespace velo
