// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/embedder/mobile_settings.h"

#include "base/android/apk_info.h"
#include "components/embedder_support/user_agent_utils.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"

namespace velo {

std::string BuildVeloUserAgent() {
  // Android 上 GetUserAgent() 在带 --use-mobile-user-agent 时会输出含
  // "Mobile" 的移动 UA；不带则是桌面 UA。
  std::string ua = embedder_support::GetUserAgent();
  const std::string& version = base::android::apk_info::package_version_name();
  if (!version.empty()) {
    ua += " SKTalk/";
    ua += version;
  }
  return ua;
}

void ApplyVeloMobileWebPreferences(blink::web_pref::WebPreferences* prefs) {
  // 与 Android WebView 的默认移动行为对齐：
  prefs->viewport_meta_enabled = true;        // 识别 <meta viewport>
  prefs->text_autosizing_enabled = true;      // 移动端字体放大
  prefs->loads_images_automatically = true;   // 自动加载图片
  prefs->use_wide_viewport = false;           // 始终按设备宽度布局
}

}  // namespace velo
