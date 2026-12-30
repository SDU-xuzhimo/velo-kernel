// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/runtime/velo_windows_runtime_host.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "velo/app/runtime/velo_runtime.h"
#include "velo/core/services/identity/user.h"
#include "velo/features/room/channel.h"
#include "velo/features/room/room.h"
#include "velo/platform/windows/identity/velo_windows_device.h"
#include "velo/platform/windows/runtime/velo_windows_runtime_factory.h"

namespace velo::windows {

namespace {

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
  device_ = GetWindowsDevice();
  runtime_ = CreateWindowsVeloRuntime(browser_context);
  if (runtime_) {
    runtime_->event_dispatcher().SetSink(this);
  }
  file_dialog_ = std::make_unique<VeloWindowsFileDialog>();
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
  snapshot.Set("version", "1.0.0");
  snapshot.Set("locale", base::i18n::GetConfiguredLocale());
  snapshot.Set("base_url", runtime_ ? runtime_->config().base_url : "");
  snapshot.Set("ws_url", runtime_ ? runtime_->config().signaling_url : "");
  snapshot.Set("auth_state",
               runtime_ ? runtime_->GetAuthState() : "uninitialized");
  snapshot.Set("runtime_state",
               runtime_ ? runtime_->GetState() : "stopped");
  snapshot.Set("device", DeviceToValue(device_));
  if (runtime_) {
    if (std::optional<User> user = runtime_->current_user()) {
      snapshot.Set("user", UserToValue(*user));
    }
  }
  if (runtime_ && runtime_->has_room()) {
    const Room room = runtime_->current_room();
    base::Value::Dict room_value;
    room_value.Set("joined", runtime_->room_joined());
    room_value.Set("id", room.id);
    room_value.Set("name", room.name);
    room_value.Set("domain_id", room.domain_id);
    snapshot.Set("room", std::move(room_value));

    base::Value::List channels;
    for (const Channel& channel : runtime_->channels()) {
      channels.Append(ChannelToValue(channel));
    }
    snapshot.Set("channels", std::move(channels));

    base::Value::List online_users;
    for (const OnlineUser& user : runtime_->online_users()) {
      online_users.Append(OnlineUserToValue(user));
    }
    snapshot.Set("online_users", std::move(online_users));
  }
  if (runtime_) {
    std::optional<base::Value> voice_state = base::JSONReader::Read(
        runtime_->GetVoiceStateJson(), base::JSON_PARSE_RFC);
    snapshot.Set("voice_state", voice_state ? std::move(*voice_state) : base::Value());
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

bool VeloWindowsRuntimeHost::SendUiEvent(const std::string& type,
                                         const std::string& payload) {
  if (!observer_.is_bound() || !observer_.is_connected()) {
    return false;
  }
  if (ui_task_runner_->RunsTasksInCurrentSequence()) {
    DispatchToObserver(type, payload);
    return true;
  }
  ui_task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(&VeloWindowsRuntimeHost::DispatchToObserver,
                     weak_factory_.GetWeakPtr(), type, payload));
  return true;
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
