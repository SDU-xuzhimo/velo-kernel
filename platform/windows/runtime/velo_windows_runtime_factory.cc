// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/runtime/velo_windows_runtime_factory.h"

#include <memory>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "content/public/browser/browser_context.h"
#include "velo/app/runtime/velo_runtime.h"
#include "velo/app/runtime/velo_runtime_config.h"
#include "velo/app/runtime/velo_runtime_dependencies.h"
#include "velo/core/chromium/network/chromium_download_transport.h"
#include "velo/core/chromium/network/chromium_http_transport.h"
#include "velo/core/chromium/network/chromium_upload_transport.h"
#include "velo/core/chromium/network/chromium_websocket_transport.h"
#include "velo/core/chromium/network/network_service.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/voice/voice_controller.h"
#include "velo/features/download/sqlite_download_store.h"
#include "velo/features/messaging/sqlite_message_store.h"
#include "velo/features/upload/sqlite_upload_store.h"
#include "velo/platform/windows/secure_storage/velo_windows_token_store.h"
#include "velo/platform/windows/embedder/velo_windows_paths.h"
#if defined(VELO_ENABLE_VOICE)
#include "velo/features/voice/audio_device_factory.h"
#include "velo/features/voice/voice_room_manager.h"
#include "velo/platform/windows/voice/velo_windows_audio_device_factory.h"
#endif

namespace velo::windows {

namespace {

#if defined(VELO_ENABLE_VOICE)
class WindowsVoiceModuleFactory : public VoiceModuleFactory {
 public:
  WindowsVoiceModuleFactory()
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

constexpr char kDefaultBaseUrl[] = "https://velo-server.tailed766f.ts.net";
constexpr char kBaseUrlSwitch[] = "velo-base-url";
constexpr char kWebSocketUrlSwitch[] = "velo-ws-url";

std::string DeriveWebSocketUrl(const std::string& base_url) {
  std::string url = base_url;
  if (url.rfind("https://", 0) == 0) {
    url = "wss://" + url.substr(8);
  } else if (url.rfind("http://", 0) == 0) {
    url = "ws://" + url.substr(7);
  }
  while (!url.empty() && url.back() == '/') {
    url.pop_back();
  }
  return url + "/ws";
}

}  // namespace

std::unique_ptr<VeloRuntime> CreateWindowsVeloRuntime(
    content::BrowserContext* browser_context) {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  std::string base_url = command_line.GetSwitchValueASCII(kBaseUrlSwitch);
  if (base_url.empty()) {
    base_url = kDefaultBaseUrl;
  }
  std::string ws_url = command_line.GetSwitchValueASCII(kWebSocketUrlSwitch);
  if (ws_url.empty()) {
    ws_url = DeriveWebSocketUrl(base_url);
  }

  const base::FilePath user_data = GetVeloUserDataDir();
  const base::FilePath data_dir = user_data.Append(FILE_PATH_LITERAL("data"));
  const base::FilePath cache_dir =
      user_data.Append(FILE_PATH_LITERAL("cache"))
          .Append(FILE_PATH_LITERAL("downloads"));
  base::CreateDirectory(data_dir);
  base::CreateDirectory(cache_dir);

  auto dispatcher = std::make_unique<EventDispatcher>();
  auto network_service = std::make_shared<VeloNetworkService>(
      dispatcher.get(),
      base::BindRepeating(
          [](content::BrowserContext* context) { return context; },
          browser_context));
  auto url_loader_factory = network_service->GetURLLoaderFactory();
  LOG(INFO) << "[velo.windows] runtime URLs base=" << base_url
            << " ws=" << ws_url << " URLLoaderFactory="
            << (url_loader_factory ? "ready" : "null");

  VeloRuntimeConfig config;
  config.base_url = base_url;
  config.signaling_url = ws_url;
  config.data_dir = data_dir;
  config.download_cache_dir = cache_dir;
  config.platform_name = "windows";
  config.app_version = "1.0.0";

  VeloRuntimeDependencies dependencies;
  dependencies.event_dispatcher = std::move(dispatcher);
  dependencies.http_transport =
      std::make_unique<ChromiumHttpTransport>(url_loader_factory);
  dependencies.token_store = std::make_unique<VeloWindowsTokenStore>();
  dependencies.message_store = std::make_unique<SQLiteMessageStore>(
      data_dir.AppendASCII("velo_messages.sqlite"));
  dependencies.upload_transport =
      std::make_unique<ChromiumUploadTransport>(url_loader_factory);
  dependencies.upload_store = std::make_unique<SQLiteUploadStore>(
      data_dir.AppendASCII("velo_uploads.sqlite"));
  dependencies.download_transport =
      std::make_unique<ChromiumDownloadTransport>(url_loader_factory);
  dependencies.download_store = std::make_unique<SQLiteDownloadStore>(
      data_dir.AppendASCII("velo_downloads.sqlite"));
  dependencies.signaling_transport =
      std::make_unique<ChromiumWebSocketTransport>(network_service);
#if defined(VELO_ENABLE_VOICE)
  dependencies.voice_module_factory =
      std::make_unique<WindowsVoiceModuleFactory>();
#endif

  return CreateVeloRuntime(std::move(config), std::move(dependencies));
}

}  // namespace velo::windows
