// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <string>

#include "base/logging.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/jni_zero/jni_zero.h"
#include "url/gurl.h"
#include "velo/android/velo_browser_main_parts.h"
#include "velo/android/velo_content_browser_client.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloActivity_jni.h"

namespace velo {

namespace {

class VeloNavigationLogger : public content::WebContentsObserver {
 public:
  explicit VeloNavigationLogger(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents) {}

  void DidFinishNavigation(content::NavigationHandle* handle) override {
    LOG(INFO) << "[velo.chromium] DidFinishNavigation url=" << handle->GetURL().spec()
              << " committed=" << handle->HasCommitted()
              << " error=" << static_cast<int>(handle->GetNetErrorCode())
              << " error_page=" << handle->IsErrorPage();
  }
};

}  // namespace

static void JNI_VeloActivity_CreateWebContents(
    JNIEnv* env,
    const jni_zero::JavaRef<jobject>& activity) {
  VeloBrowserMainParts* parts = VeloContentBrowserClient::GetBrowserMainParts();
  if (!parts) {
    LOG(ERROR) << "[velo.chromium] CreateWebContents: no VeloBrowserMainParts yet";
    return;
  }

  content::WebContents* web_contents = parts->GetOrCreateWebContents();

  // Install a one-off navigation logger to see whether network navigation works.
  static VeloNavigationLogger* logger
      [[maybe_unused]] = new VeloNavigationLogger(web_contents);

  // Hand the Java WebContents wrapper to the Activity so it can build the
  // ContentView / ContentViewRenderView (the "three-piece" set). The Java side
  // calls back into LoadStartUrl() once the view is attached and visible.
  Java_VeloActivity_onWebContentsReady(env, activity,
                                       web_contents->GetJavaWebContents());
}

static void JNI_VeloActivity_LoadStartUrl(
    JNIEnv* env,
    const jni_zero::JavaRef<jobject>& activity) {
  VeloBrowserMainParts* parts = VeloContentBrowserClient::GetBrowserMainParts();
  if (!parts) {
    return;
  }
  content::WebContents* web_contents = parts->GetOrCreateWebContents();

  // 阶段 4 验证：直接打开诊断 WebUI（后续加固阶段会移除此硬编码）。
  content::NavigationController::LoadURLParams params(
      GURL("chrome://velo-diagnostics/"));
  web_contents->GetController().LoadURLWithParams(params);
}

}  // namespace velo

DEFINE_JNI(VeloActivity)
