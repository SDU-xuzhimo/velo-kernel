// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/embedder/browser_context.h"

#include <memory>

#include "base/path_service.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/keyed_service/core/dependency_manager.h"
#include "components/keyed_service/core/simple_dependency_manager.h"
#include "components/keyed_service/core/simple_factory_key.h"
#include "components/keyed_service/core/simple_key_map.h"

namespace velo {

VeloBrowserContext::VeloBrowserContext() {
  CHECK(base::PathService::Get(base::DIR_ANDROID_APP_DATA, &path_));
  key_ = std::make_unique<SimpleFactoryKey>(path_, /*off_the_record=*/false);
  SimpleKeyMap::GetInstance()->Associate(this, key_.get());
  BrowserContextDependencyManager::GetInstance()
      ->CreateBrowserContextServices(this);
}

VeloBrowserContext::~VeloBrowserContext() {
  NotifyWillBeDestroyed();
  DependencyManager::PerformInterlockedTwoPhaseShutdown(
      BrowserContextDependencyManager::GetInstance(), this,
      SimpleDependencyManager::GetInstance(), key_.get());
  SimpleKeyMap::GetInstance()->Dissociate(this);
  ShutdownStoragePartitions();
}

base::FilePath VeloBrowserContext::GetPath() const {
  return path_;
}

std::unique_ptr<content::ZoomLevelDelegate>
VeloBrowserContext::CreateZoomLevelDelegate(const base::FilePath&) {
  return nullptr;
}

bool VeloBrowserContext::IsOffTheRecord() {
  return false;
}

content::DownloadManagerDelegate*
VeloBrowserContext::GetDownloadManagerDelegate() {
  return nullptr;
}

content::BrowserPluginGuestManager* VeloBrowserContext::GetGuestManager() {
  return nullptr;
}

storage::SpecialStoragePolicy* VeloBrowserContext::GetSpecialStoragePolicy() {
  return nullptr;
}

content::PlatformNotificationService*
VeloBrowserContext::GetPlatformNotificationService() {
  return nullptr;
}

content::PushMessagingService* VeloBrowserContext::GetPushMessagingService() {
  return nullptr;
}

content::StorageNotificationService*
VeloBrowserContext::GetStorageNotificationService() {
  return nullptr;
}

content::SSLHostStateDelegate* VeloBrowserContext::GetSSLHostStateDelegate() {
  return nullptr;
}

content::PermissionControllerDelegate*
VeloBrowserContext::GetPermissionControllerDelegate() {
  return nullptr;
}

content::ClientHintsControllerDelegate*
VeloBrowserContext::GetClientHintsControllerDelegate() {
  return nullptr;
}

content::BackgroundFetchDelegate*
VeloBrowserContext::GetBackgroundFetchDelegate() {
  return nullptr;
}

content::BackgroundSyncController*
VeloBrowserContext::GetBackgroundSyncController() {
  return nullptr;
}

content::BrowsingDataRemoverDelegate*
VeloBrowserContext::GetBrowsingDataRemoverDelegate() {
  return nullptr;
}

content::ContentIndexProvider* VeloBrowserContext::GetContentIndexProvider() {
  return nullptr;
}

content::ReduceAcceptLanguageControllerDelegate*
VeloBrowserContext::GetReduceAcceptLanguageControllerDelegate() {
  return nullptr;
}

content::OriginTrialsControllerDelegate*
VeloBrowserContext::GetOriginTrialsControllerDelegate() {
  return nullptr;
}

}  // namespace velo
