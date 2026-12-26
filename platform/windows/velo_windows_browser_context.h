// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_VELO_WINDOWS_BROWSER_CONTEXT_H_
#define VELO_PLATFORM_WINDOWS_VELO_WINDOWS_BROWSER_CONTEXT_H_

#include <memory>

#include "base/files/file_path.h"
#include "content/public/browser/browser_context.h"

namespace velo::windows {

// Minimal BrowserContext rooted at %LOCALAPPDATA%\Velo\chromium.
class VeloWindowsBrowserContext : public content::BrowserContext {
 public:
  explicit VeloWindowsBrowserContext(const base::FilePath& path);
  VeloWindowsBrowserContext(const VeloWindowsBrowserContext&) = delete;
  VeloWindowsBrowserContext& operator=(const VeloWindowsBrowserContext&) =
      delete;
  ~VeloWindowsBrowserContext() override;

  // content::BrowserContext:
  base::FilePath GetPath() const override;
  std::unique_ptr<content::ZoomLevelDelegate> CreateZoomLevelDelegate(
      const base::FilePath& partition_path) override;
  bool IsOffTheRecord() override;
  content::DownloadManagerDelegate* GetDownloadManagerDelegate() override;
  content::BrowserPluginGuestManager* GetGuestManager() override;
  storage::SpecialStoragePolicy* GetSpecialStoragePolicy() override;
  content::PlatformNotificationService* GetPlatformNotificationService()
      override;
  content::PushMessagingService* GetPushMessagingService() override;
  content::StorageNotificationService* GetStorageNotificationService() override;
  content::SSLHostStateDelegate* GetSSLHostStateDelegate() override;
  content::PermissionControllerDelegate* GetPermissionControllerDelegate()
      override;
  content::ClientHintsControllerDelegate* GetClientHintsControllerDelegate()
      override;
  content::BackgroundFetchDelegate* GetBackgroundFetchDelegate() override;
  content::BackgroundSyncController* GetBackgroundSyncController() override;
  content::BrowsingDataRemoverDelegate* GetBrowsingDataRemoverDelegate() override;
  content::ContentIndexProvider* GetContentIndexProvider() override;
  content::ReduceAcceptLanguageControllerDelegate*
  GetReduceAcceptLanguageControllerDelegate() override;
  content::OriginTrialsControllerDelegate* GetOriginTrialsControllerDelegate()
      override;

 private:
  const base::FilePath path_;
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_VELO_WINDOWS_BROWSER_CONTEXT_H_
