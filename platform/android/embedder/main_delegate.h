// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_EMBEDDER_MAIN_DELEGATE_H_
#define VELO_PLATFORM_ANDROID_EMBEDDER_MAIN_DELEGATE_H_

#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "content/public/app/content_main_delegate.h"
#include "content/public/common/main_function_params.h"

namespace velo {

class VeloContentBrowserClient;
class VeloContentClient;

// Minimal ContentMainDelegate for Velo. Mirrors content_shell's delegate but
// keeps only what is needed to boot the Content browser process.
class VeloMainDelegate : public content::ContentMainDelegate {
 public:
  VeloMainDelegate();
  VeloMainDelegate(const VeloMainDelegate&) = delete;
  VeloMainDelegate& operator=(const VeloMainDelegate&) = delete;
  ~VeloMainDelegate() override;

  // content::ContentMainDelegate:
  std::variant<int, content::MainFunctionParams> RunProcess(
      const std::string& process_type,
      content::MainFunctionParams main_function_params) override;
  void PreSandboxStartup() override;
  content::ContentClient* CreateContentClient() override;
  content::ContentBrowserClient* CreateContentBrowserClient() override;

 private:
  static void InitializeResourceBundle();

  std::unique_ptr<VeloContentClient> content_client_;
  std::unique_ptr<VeloContentBrowserClient> browser_client_;
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_EMBEDDER_MAIN_DELEGATE_H_
