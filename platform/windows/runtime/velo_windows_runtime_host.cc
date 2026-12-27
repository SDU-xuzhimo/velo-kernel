// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/runtime/velo_windows_runtime_host.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "velo/app/runtime/velo_runtime.h"
#include "velo/app/session/session_manager.h"
#include "velo/core/chromium/network/chromium_download_transport.h"
#include "velo/core/chromium/network/chromium_http_transport.h"
#include "velo/core/chromium/network/chromium_upload_transport.h"
#include "velo/core/chromium/network/chromium_websocket_transport.h"
#include "velo/core/chromium/network/network_service.h"
#include "velo/features/download/sqlite_download_store.h"
#include "velo/features/messaging/sqlite_message_store.h"
#include "velo/features/room/channel.h"
#include "velo/features/room/room.h"
#include "velo/features/room/room_manager.h"
#include "velo/features/upload/sqlite_upload_store.h"
#include "velo/platform/windows/identity/velo_windows_device.h"
#include "velo/platform/windows/secure_storage/velo_windows_token_store.h"
#include "velo/platform/windows/velo_windows_paths.h"

namespace velo::windows {

namespace {

constexpr char kDefaultBaseUrl[] = "http://127.0.0.1:8787";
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

base::Value::Dict UserToValue(const User& user) {
  base::Value::Dict value;
  value.Set("id", user.id);
  value.Set("username", user.username);
  value.Set("display_name", user.display_name);
  value.Set("avatar_file_id", user.avatar_file_id);
  value.Set("password_change_required", user.password_change_required);
  return value;
}

base::Value::Dict DeviceToValue(const Device& device) {
  base::Value::Dict value;
  value.Set("id", device.id);
  value.Set("name", device.name);
  value.Set("platform", device.platform);
  return value;
}

}  // namespace

VeloWindowsRuntimeHost::VeloWindowsRuntimeHost(
    content::BrowserContext* browser_context)
    : ui_task_runner_(content::GetUIThreadTaskRunner({})) {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  base_url_ = command_line.GetSwitchValueASCII(kBaseUrlSwitch);
  if (base_url_.empty()) {
    base_url_ = kDefaultBaseUrl;
  }
  ws_url_ = command_line.GetSwitchValueASCII(kWebSocketUrlSwitch);
  if (ws_url_.empty()) {
    ws_url_ = DeriveWebSocketUrl(base_url_);
  }
  device_ = GetWindowsDevice();

  const base::FilePath user_data = GetVeloUserDataDir();
  base::CreateDirectory(user_data.Append(FILE_PATH_LITERAL("data")));
  base::CreateDirectory(user_data.Append(FILE_PATH_LITERAL("cache"))
                            .Append(FILE_PATH_LITERAL("downloads")));

  runtime_ = std::make_unique<VeloRuntime>();
  runtime_->event_dispatcher().SetSink(this);
  file_dialog_ = std::make_unique<VeloWindowsFileDialog>();

  network_service_ = std::make_shared<VeloNetworkService>(
      &runtime_->event_dispatcher(),
      base::BindRepeating(
          [](content::BrowserContext* context) { return context; },
          browser_context));
  auto factory = network_service_->GetURLLoaderFactory();
  LOG(INFO) << "[velo.windows] runtime URLs base=" << base_url_
            << " ws=" << ws_url_ << " URLLoaderFactory="
            << (factory ? "ready" : "null");

  runtime_->InitializeAuth(
      std::make_unique<ChromiumHttpTransport>(factory),
      std::make_unique<VeloWindowsTokenStore>(), base_url_);

  const base::FilePath data_dir =
      user_data.Append(FILE_PATH_LITERAL("data"));
  runtime_->InitializeMessageStore(std::make_unique<SQLiteMessageStore>(
      data_dir.AppendASCII("velo_messages.sqlite")));
  runtime_->InitializeUpload(
      std::make_unique<ChromiumUploadTransport>(factory),
      std::make_unique<SQLiteUploadStore>(
          data_dir.AppendASCII("velo_uploads.sqlite")),
      base_url_);
  const base::FilePath cache_dir =
      user_data.Append(FILE_PATH_LITERAL("cache"))
          .Append(FILE_PATH_LITERAL("downloads"));
  runtime_->InitializeDownload(
      std::make_unique<ChromiumDownloadTransport>(factory),
      std::make_unique<SQLiteDownloadStore>(
          data_dir.AppendASCII("velo_downloads.sqlite")),
      base_url_, cache_dir.AsUTF8Unsafe());

  runtime_->InitializeSignaling(
      std::make_unique<ChromiumWebSocketTransport>(network_service_), ws_url_);
}

VeloWindowsRuntimeHost::~VeloWindowsRuntimeHost() {
  ClearObserver();
  if (runtime_) {
    runtime_->event_dispatcher().SetSink(nullptr);
    runtime_->Stop();
  }
}

void VeloWindowsRuntimeHost::Initialize() {
  if (runtime_) {
    runtime_->Start();
  }
}

void VeloWindowsRuntimeHost::SetObserver(
    mojo::PendingRemote<velo::mojom::VeloUiObserver> observer) {
  observer_.reset();
  observer_.Bind(std::move(observer));
  observer_.set_disconnect_handler(base::BindOnce(
      &VeloWindowsRuntimeHost::OnObserverDisconnected,
      weak_factory_.GetWeakPtr()));
  if (observer_.is_bound() && observer_.is_connected()) {
    observer_->OnEvent("velo.ready", "{\"message\":\"subscribed\"}");
  }
}

void VeloWindowsRuntimeHost::ClearObserver() {
  if (observer_.is_bound()) {
    observer_.reset();
  }
}

void VeloWindowsRuntimeHost::OnObserverDisconnected() {
  LOG(INFO) << "[velo.windows] WebUI observer disconnected";
}

std::string VeloWindowsRuntimeHost::GetBootstrapJson() {
  base::Value::Dict snapshot;
  snapshot.Set("app", "velo");
  snapshot.Set("platform", "windows");
  snapshot.Set("version", "0.1.0");
  snapshot.Set("locale", base::i18n::GetConfiguredLocale());
  snapshot.Set("base_url", base_url_);
  snapshot.Set("ws_url", ws_url_);
  snapshot.Set("auth_state",
               runtime_ ? runtime_->GetAuthState() : "uninitialized");
  snapshot.Set("runtime_state",
               runtime_ ? runtime_->GetState() : "stopped");
  snapshot.Set("device", DeviceToValue(device_));
  if (runtime_ && runtime_->session_manager()) {
    snapshot.Set("user", UserToValue(runtime_->session_manager()->user()));
  }
  if (runtime_ && runtime_->room_manager()) {
    RoomManager* room_manager = runtime_->room_manager();
    base::Value::Dict room;
    room.Set("joined", room_manager->joined());
    room.Set("id", room_manager->current_room().id);
    room.Set("name", room_manager->current_room().name);
    room.Set("domain_id", room_manager->current_room().domain_id);
    snapshot.Set("room", std::move(room));

    base::Value::List channels;
    for (const Channel& channel : room_manager->channels()) {
      channels.Append(ChannelToValue(channel));
    }
    snapshot.Set("channels", std::move(channels));
  }
  snapshot.Set(
      "snapshot_ms",
      static_cast<double>(base::Time::Now().InMillisecondsSinceUnixEpoch()));
  std::string json;
  base::JSONWriter::Write(snapshot, &json);
  return json;
}

std::string VeloWindowsRuntimeHost::Ping(const std::string& message) {
  if (runtime_) {
    return runtime_->Ping(message);
  }
  if (observer_.is_bound() && observer_.is_connected()) {
    observer_->OnEvent("ping", message);
  }
  return "pong:" + message;
}

void VeloWindowsRuntimeHost::OnEvent(const std::string& type,
                                     const std::string& payload) {
  if (ui_task_runner_->RunsTasksInCurrentSequence()) {
    DispatchToObserver(type, payload);
    return;
  }
  ui_task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(&VeloWindowsRuntimeHost::DispatchToObserver,
                     weak_factory_.GetWeakPtr(), type, payload));
}

void VeloWindowsRuntimeHost::DispatchToObserver(const std::string& type,
                                                const std::string& payload) {
  if (observer_.is_bound() && observer_.is_connected()) {
    observer_->OnEvent(type, payload);
  }
}

}  // namespace velo::windows
