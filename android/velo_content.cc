// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <string>
#include <string_view>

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

namespace {

// Percent-encodes an HTML payload into a data: URL. Raw '#' in a URL starts the
// fragment, so the document must be fully encoded (this was why a plain HTML
// string rendered blank).
std::string MakeHtmlDataUrl(const std::string& html) {
  static constexpr std::string_view kHex = "0123456789ABCDEF";
  std::string url = "data:text/html;charset=utf-8,";
  url.reserve(url.size() + html.size() * 3);
  for (unsigned char c : html) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      url.push_back(static_cast<char>(c));
    } else {
      url.push_back('%');
      url.push_back(kHex.at(c >> 4));
      url.push_back(kHex.at(c & 0x0F));
    }
  }
  return url;
}

}  // namespace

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

  const std::string html =
      "<html><body><h1>Hello Velo</h1>"
      "<p>Rendered by Chromium Content.</p></body></html>";
  content::NavigationController::LoadURLParams params(
      GURL(MakeHtmlDataUrl(html)));
  web_contents->GetController().LoadURLWithParams(params);
}

}  // namespace velo

DEFINE_JNI(VeloActivity)
