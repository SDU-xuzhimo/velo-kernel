// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_EMBEDDER_MOBILE_SETTINGS_H_
#define VELO_PLATFORM_ANDROID_EMBEDDER_MOBILE_SETTINGS_H_

#include <string>

namespace blink::web_pref {
struct WebPreferences;
}

namespace velo {

// 构建 SKTalk 的移动端 UA：默认移动 UA + " SKTalk/<app_version>"。
std::string BuildVeloUserAgent();

// 应用移动端渲染相关的 WebPreferences（viewport / 文字放大 / 图片 / 宽视口）。
void ApplyVeloMobileWebPreferences(blink::web_pref::WebPreferences* prefs);

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_EMBEDDER_MOBILE_SETTINGS_H_
