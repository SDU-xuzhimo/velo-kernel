// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_ANDROID_EMBEDDER_BROWSER_CONTEXT_H_
#define VELO_PLATFORM_ANDROID_EMBEDDER_BROWSER_CONTEXT_H_

#include <memory>

#include "base/files/file_path.h"
#include "content/public/browser/browser_context.h"

class SimpleFactoryKey;

namespace velo {

// Minimal BrowserContext. Most delegates are intentionally null; this is enough
// to create a WebContents and load a data: URL. A full embedder would provide
// download/permission/network services here.
class VeloBrowserContext : public content::BrowserContext {
 public:
  VeloBrowserContext();
  VeloBrowserContext(const VeloBrowserContext&) = delete;
  VeloBrowserContext& operator=(const VeloBrowserContext&) = delete;
  ~VeloBrowserContext() override;

  // content::BrowserContext:
  base::FilePath GetPath() const override;
  std::unique_ptr<content::ZoomLevelDelegate> CreateZoomLevelDelegate(
      const base::FilePath& partition_path) override;
  bool IsOffTheRecord() override;
  content::DownloadManagerDelegate* GetDownloadManagerDelegate() override;
  content::BrowserPluginGuestManager* GetGuestManager() override;
  storage::SpecialStoragePolicy* GetSpecialStoragePolicy() override;
  content::PlatformNotificationService* GetPlatformNotificationService() override;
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
  base::FilePath path_;
  std::unique_ptr<SimpleFactoryKey> key_;
};

}  // namespace velo

#endif  // VELO_PLATFORM_ANDROID_EMBEDDER_BROWSER_CONTEXT_H_
