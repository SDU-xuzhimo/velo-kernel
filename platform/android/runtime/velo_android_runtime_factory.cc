// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/runtime/velo_android_runtime_factory.h"

#include <memory>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "content/public/browser/browser_context.h"
#include "velo/app/runtime/velo_runtime_config.h"
#include "velo/app/runtime/velo_runtime_dependencies.h"
#include "velo/core/chromium/network/chromium_download_transport.h"
#include "velo/core/chromium/network/chromium_http_transport.h"
#include "velo/core/chromium/network/chromium_upload_transport.h"
#include "velo/core/chromium/network/chromium_websocket_transport.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/voice/voice_controller.h"
#include "velo/features/download/sqlite_download_store.h"
#include "velo/features/messaging/sqlite_message_store.h"
#include "velo/features/upload/sqlite_upload_store.h"
#include "velo/platform/android/embedder/browser_context.h"
#include "velo/platform/android/embedder/browser_main_parts.h"
#include "velo/platform/android/embedder/content_browser_client.h"
#include "velo/platform/android/secure_storage/android_secure_token_store.h"
#if defined(VELO_ENABLE_VOICE)
#include "velo/features/voice/audio_device_factory.h"
#include "velo/features/voice/voice_room_manager.h"
#include "velo/platform/android/voice/android_audio_device_factory.h"
#endif

namespace velo {

namespace {

#if defined(VELO_ENABLE_VOICE)
class AndroidVoiceModuleFactory : public VoiceModuleFactory {
 public:
  AndroidVoiceModuleFactory()
      : audio_device_factory_(CreatePlatformAudioDeviceFactory()) {}

  std::unique_ptr<VoiceController> Create(
      SignalingClient* signaling,
      EventDispatcher* dispatcher,
      RoomManager* room_manager) override {
    return std::make_unique<VoiceRoomManager>(
        signaling, dispatcher, base::SequencedTaskRunner::GetCurrentDefault(),
        audio_device_factory_.get(), room_manager);
  }

 private:
  std::unique_ptr<AudioDeviceFactory> audio_device_factory_;
};
#endif

}  // namespace

VeloAndroidRuntime::VeloAndroidRuntime(
    std::unique_ptr<VeloRuntime> runtime,
    std::shared_ptr<VeloNetworkService> network_service)
    : runtime(std::move(runtime)),
      network_service(std::move(network_service)) {}

VeloAndroidRuntime::VeloAndroidRuntime(VeloAndroidRuntime&&) = default;
VeloAndroidRuntime& VeloAndroidRuntime::operator=(VeloAndroidRuntime&&) =
    default;
VeloAndroidRuntime::~VeloAndroidRuntime() = default;

VeloAndroidRuntime CreateAndroidVeloRuntime(
    const std::string& auth_base_url,
    const std::string& signaling_url,
    const std::string& storage_dir) {
  const std::string auth_base =
      auth_base_url.empty() ? "http://127.0.0.1:8787" : auth_base_url;
  const std::string signaling =
      signaling_url.empty() ? "ws://127.0.0.1:8787/ws" : signaling_url;
  const base::FilePath data_dir = base::FilePath::FromUTF8Unsafe(storage_dir);
  const base::FilePath download_cache_dir =
      data_dir.Append(FILE_PATH_LITERAL("download_cache"));

  auto dispatcher = std::make_unique<EventDispatcher>();
  auto network_service = std::make_shared<VeloNetworkService>(
      dispatcher.get(),
      base::BindRepeating([]() -> content::BrowserContext* {
        VeloBrowserMainParts* parts =
            VeloContentBrowserClient::GetBrowserMainParts();
        return parts ? parts->GetBrowserContext() : nullptr;
      }));
  auto url_loader_factory = network_service->GetURLLoaderFactory();
  LOG(INFO) << "[velo.auth] URLLoaderFactory "
            << (url_loader_factory ? "ready" : "null");

  VeloRuntimeConfig config;
  config.base_url = auth_base;
  config.signaling_url = signaling;
  config.data_dir = data_dir;
  config.download_cache_dir = download_cache_dir;
  config.platform_name = "android";

  VeloRuntimeDependencies dependencies;
  dependencies.event_dispatcher = std::move(dispatcher);
  dependencies.http_transport =
      std::make_unique<ChromiumHttpTransport>(url_loader_factory);
  dependencies.token_store = std::make_unique<AndroidSecureTokenStore>();
  dependencies.message_store = std::make_unique<SQLiteMessageStore>(
      data_dir.Append(FILE_PATH_LITERAL("velo_messages.sqlite")));
  dependencies.upload_transport =
      std::make_unique<ChromiumUploadTransport>(url_loader_factory);
  dependencies.upload_store = std::make_unique<SQLiteUploadStore>(
      data_dir.Append(FILE_PATH_LITERAL("velo_uploads.sqlite")));
  dependencies.download_transport =
      std::make_unique<ChromiumDownloadTransport>(url_loader_factory);
  dependencies.download_store = std::make_unique<SQLiteDownloadStore>(
      data_dir.Append(FILE_PATH_LITERAL("velo_downloads.sqlite")));
  dependencies.signaling_transport =
      std::make_unique<ChromiumWebSocketTransport>(network_service);
#if defined(VELO_ENABLE_VOICE)
  dependencies.voice_module_factory =
      std::make_unique<AndroidVoiceModuleFactory>();
#endif

  std::unique_ptr<VeloRuntime> runtime =
      CreateVeloRuntime(std::move(config), std::move(dependencies));
  return VeloAndroidRuntime(std::move(runtime), std::move(network_service));
}

}  // namespace velo
