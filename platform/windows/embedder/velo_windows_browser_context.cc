// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/embedder/velo_windows_browser_context.h"

#include "content/public/browser/storage_partition.h"

namespace velo::windows {

VeloWindowsBrowserContext::VeloWindowsBrowserContext(
    const base::FilePath& path)
    : path_(path) {}

VeloWindowsBrowserContext::~VeloWindowsBrowserContext() {
  NotifyWillBeDestroyed();
  ShutdownStoragePartitions();
}

base::FilePath VeloWindowsBrowserContext::GetPath() const {
  return path_;
}

std::unique_ptr<content::ZoomLevelDelegate>
VeloWindowsBrowserContext::CreateZoomLevelDelegate(const base::FilePath&) {
  return nullptr;
}

bool VeloWindowsBrowserContext::IsOffTheRecord() {
  return false;
}

content::DownloadManagerDelegate*
VeloWindowsBrowserContext::GetDownloadManagerDelegate() {
  return nullptr;
}

content::BrowserPluginGuestManager*
VeloWindowsBrowserContext::GetGuestManager() {
  return nullptr;
}

storage::SpecialStoragePolicy*
VeloWindowsBrowserContext::GetSpecialStoragePolicy() {
  return nullptr;
}

content::PlatformNotificationService*
VeloWindowsBrowserContext::GetPlatformNotificationService() {
  return nullptr;
}

content::PushMessagingService*
VeloWindowsBrowserContext::GetPushMessagingService() {
  return nullptr;
}

content::StorageNotificationService*
VeloWindowsBrowserContext::GetStorageNotificationService() {
  return nullptr;
}

content::SSLHostStateDelegate*
VeloWindowsBrowserContext::GetSSLHostStateDelegate() {
  return nullptr;
}

content::PermissionControllerDelegate*
VeloWindowsBrowserContext::GetPermissionControllerDelegate() {
  return nullptr;
}

content::ClientHintsControllerDelegate*
VeloWindowsBrowserContext::GetClientHintsControllerDelegate() {
  return nullptr;
}

content::BackgroundFetchDelegate*
VeloWindowsBrowserContext::GetBackgroundFetchDelegate() {
  return nullptr;
}

content::BackgroundSyncController*
VeloWindowsBrowserContext::GetBackgroundSyncController() {
  return nullptr;
}

content::BrowsingDataRemoverDelegate*
VeloWindowsBrowserContext::GetBrowsingDataRemoverDelegate() {
  return nullptr;
}

content::ContentIndexProvider*
VeloWindowsBrowserContext::GetContentIndexProvider() {
  return nullptr;
}

content::ReduceAcceptLanguageControllerDelegate*
VeloWindowsBrowserContext::GetReduceAcceptLanguageControllerDelegate() {
  return nullptr;
}

content::OriginTrialsControllerDelegate*
VeloWindowsBrowserContext::GetOriginTrialsControllerDelegate() {
  return nullptr;
}

}  // namespace velo::windows
