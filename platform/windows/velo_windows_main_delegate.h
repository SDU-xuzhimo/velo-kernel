// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_MAIN_DELEGATE_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_MAIN_DELEGATE_H_

#include <memory>
#include <optional>

#include "content/public/app/content_main_delegate.h"

namespace content {
class ContentBrowserClient;
class ContentClient;
}

namespace velo::windows {

class VeloWindowsMainDelegate : public content::ContentMainDelegate {
 public:
  VeloWindowsMainDelegate();
  VeloWindowsMainDelegate(const VeloWindowsMainDelegate&) = delete;
  VeloWindowsMainDelegate& operator=(const VeloWindowsMainDelegate&) = delete;
  ~VeloWindowsMainDelegate() override;

 private:
  // content::ContentMainDelegate:
  std::optional<int> BasicStartupComplete() override;
  void PreSandboxStartup() override;
  content::ContentClient* CreateContentClient() override;
  content::ContentBrowserClient* CreateContentBrowserClient() override;

  std::unique_ptr<content::ContentClient> content_client_;
  std::unique_ptr<content::ContentBrowserClient> content_browser_client_;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_MAIN_DELEGATE_H_
