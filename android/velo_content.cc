// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "base/logging.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "third_party/jni_zero/jni_zero.h"
#include "url/gurl.h"
#include "velo/android/velo_browser_main_parts.h"
#include "velo/android/velo_content_browser_client.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "velo/velo_jni/VeloActivity_jni.h"

namespace velo {

static void JNI_VeloActivity_CreateWebContents(
    JNIEnv* env,
    const jni_zero::JavaRef<jobject>& activity) {
  VeloBrowserMainParts* parts = VeloContentBrowserClient::GetBrowserMainParts();
  if (!parts) {
    LOG(ERROR) << "[velo] CreateWebContents: no VeloBrowserMainParts yet";
    return;
  }

  content::WebContents* web_contents = parts->GetOrCreateWebContents();

  // Hand the Java WebContents wrapper to the Activity so it can build the
  // ContentView / ContentViewRenderView (the "three-piece" set).
  Java_VeloActivity_onWebContentsReady(env, activity,
                                       web_contents->GetJavaWebContents());

  content::NavigationController::LoadURLParams params(GURL(
      "data:text/html,<html><body style='background:#1b1b2f;color:#eee;"
      "font-family:sans-serif;text-align:center;padding-top:40px'>"
      "<h1>Hello Velo</h1><p>Rendered by Chromium Content.</p>"
      "</body></html>"));
  web_contents->GetController().LoadURLWithParams(params);
}

}  // namespace velo

DEFINE_JNI(VeloActivity)
