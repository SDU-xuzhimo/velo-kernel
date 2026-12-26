// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/webui/velo_ui_controller.h"

#include <memory>
#include <string>
#include <utility>

#include "base/i18n/rtl.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velo/app/session/session_manager.h"
#include "velo/app/runtime/velo_runtime.h"
#include "velo/core/services/identity/device.h"
#include "velo/platform/windows/velo_windows_browser_main_parts.h"
#include "velo/platform/windows/velo_windows_content_browser_client.h"
#include "velo/platform/windows/runtime/velo_windows_runtime_host.h"
#include "velo/grit/velo_ui_resources.h"
#include "velo/grit/velo_ui_resources_map.h"

namespace velo::windows {

namespace {

constexpr char kHost[] = "velo";

void SetTrustedWebUiCsp(content::WebUIDataSource* source) {
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ScriptSrc,
      "script-src chrome://resources 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameSrc, "frame-src 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::FrameAncestors,
      "frame-ancestors 'self';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::RequireTrustedTypesFor,
      "require-trusted-types-for 'script';");
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::TrustedTypes,
      "trusted-types parse-html-subset sanitize-inner-html static-types "
      "lit-html-desktop polymer-html-literal "
      "polymer-template-event-attribute-policy;");
}

std::string DefaultBootstrapJson() {
  base::Value::Dict snapshot;
  snapshot.Set("app", "velo");
  snapshot.Set("platform", "windows");
  snapshot.Set("locale", base::i18n::GetConfiguredLocale());
  snapshot.Set("auth_state", "uninitialized");
  snapshot.Set(
      "snapshot_ms",
      static_cast<double>(base::Time::Now().InMillisecondsSinceUnixEpoch()));
  std::string json;
  base::JSONWriter::Write(snapshot, &json);
  return json;
}

VeloWindowsRuntimeHost* GetRuntimeHost() {
  VeloWindowsBrowserMainParts* parts =
      VeloWindowsContentBrowserClient::GetBrowserMainParts();
  return parts ? parts->runtime_host() : nullptr;
}

}  // namespace

class VeloUiPageHandler : public velo::mojom::VeloUi {
 public:
  VeloUiPageHandler(mojo::PendingReceiver<velo::mojom::VeloUi> receiver,
                    VeloWindowsRuntimeHost* host)
      : receiver_(this, std::move(receiver)), host_(host) {}
  VeloUiPageHandler(const VeloUiPageHandler&) = delete;
  VeloUiPageHandler& operator=(const VeloUiPageHandler&) = delete;
  ~VeloUiPageHandler() override = default;

  // velo::mojom::VeloUi:
  void Subscribe(
      mojo::PendingRemote<velo::mojom::VeloUiObserver> observer) override {
    LOG(INFO) << "[velo.windows] VeloUi Subscribe";
    if (host_) {
      host_->SetObserver(std::move(observer));
    }
  }

  void Ping(const std::string& message, PingCallback callback) override {
    LOG(INFO) << "[velo.windows] VeloUi Ping: " << message;
    std::string reply;
    if (host_) {
      reply = host_->Ping(message);
    } else {
      reply = "pong:" + message;
    }
    std::move(callback).Run(std::move(reply));
  }

  void GetBootstrap(GetBootstrapCallback callback) override {
    LOG(INFO) << "[velo.windows] VeloUi GetBootstrap";
    std::string json =
        host_ ? host_->GetBootstrapJson() : DefaultBootstrapJson();
    std::move(callback).Run(std::move(json));
  }

  void RestoreSession() override {
    if (auto* manager = session_manager()) {
      manager->Restore();
    }
  }

  void Login(const std::string& username,
             const std::string& password,
             const std::string& device_id,
             const std::string& device_name,
             const std::string& platform) override {
    if (auto* manager = session_manager()) {
      manager->Login(username, password,
                     BuildDevice(device_id, device_name, platform));
    }
  }

  void Register(const std::string& username,
                const std::string& password,
                const std::string& device_id,
                const std::string& device_name,
                const std::string& platform) override {
    if (auto* manager = session_manager()) {
      manager->Register(username, password,
                        BuildDevice(device_id, device_name, platform));
    }
  }

  void Logout() override {
    if (auto* manager = session_manager()) {
      manager->Logout();
    }
  }

  void LoadSessions() override {
    if (auto* manager = session_manager()) {
      manager->LoadSessions();
    }
  }

  void RevokeSession(const std::string& session_id) override {
    if (auto* manager = session_manager()) {
      manager->RevokeSession(session_id);
    }
  }

  void LogoutAll() override {
    if (auto* manager = session_manager()) {
      manager->LogoutAll();
    }
  }

  void ChangePassword(const std::string& old_password,
                      const std::string& new_password) override {
    if (auto* manager = session_manager()) {
      manager->ChangePassword(old_password, new_password);
    }
  }

  void UpdateProfile(const std::string& display_name,
                     const std::string& avatar_file_id) override {
    if (auto* manager = session_manager()) {
      manager->UpdateProfile(display_name, avatar_file_id);
    }
  }

  void CreateChannel(const std::string& name,
                     const std::string& kind) override {
    if (auto* r = runtime()) {
      r->CreateChannel(name, kind);
    }
  }

  void OpenChannel(const std::string& channel_id) override {
    if (auto* r = runtime()) {
      r->OpenChannel(channel_id);
    }
  }

  void CloseChannel(const std::string& channel_id) override {
    if (auto* r = runtime()) {
      r->CloseChannel(channel_id);
    }
  }

  void LoadOlderMessages(const std::string& channel_id) override {
    if (auto* r = runtime()) {
      r->LoadOlderMessages(channel_id);
    }
  }

  void SendChatMessage(const std::string& body) override {
    if (auto* r = runtime()) {
      r->SendChatMessage(body);
    }
  }

  void SendChatAttachment(const std::string& file_id,
                          const std::string& kind,
                          const std::string& name,
                          const std::string& mime,
                          int64_t size_bytes,
                          bool sticker) override {
    if (auto* r = runtime()) {
      r->SendChatAttachment(file_id, kind, name, mime, size_bytes, sticker);
    }
  }

  void DeleteMessage(const std::string& message_id) override {
    if (auto* r = runtime()) {
      r->DeleteMessage(message_id);
    }
  }

  void GetEmojiCatalogJson(GetEmojiCatalogJsonCallback callback) override {
    auto* r = runtime();
    std::move(callback).Run(r ? r->GetEmojiCatalogJson()
                              : std::string("{\"packs\":[]}"));
  }

  void GetEmojiDisplayText(const std::string& body,
                           GetEmojiDisplayTextCallback callback) override {
    auto* r = runtime();
    std::move(callback).Run(r ? r->GetEmojiDisplayText(body) : body);
  }

  void GetEmojiToken(const std::string& pack_id,
                     const std::string& item_id,
                     GetEmojiTokenCallback callback) override {
    auto* r = runtime();
    std::move(callback).Run(r ? r->GetEmojiToken(pack_id, item_id)
                              : std::string());
  }

  void GetStickersJson(GetStickersJsonCallback callback) override {
    auto* r = runtime();
    std::move(callback).Run(r ? r->GetStickersJson()
                              : std::string("{\"stickers\":[]}"));
  }

  void AddSticker(const std::string& file_id) override {
    if (auto* r = runtime()) {
      r->AddSticker(file_id);
    }
  }

  void RemoveSticker(const std::string& file_id) override {
    if (auto* r = runtime()) {
      r->RemoveSticker(file_id);
    }
  }

 private:
  VeloRuntime* runtime() { return host_ ? host_->runtime() : nullptr; }

  SessionManager* session_manager() {
    VeloRuntime* r = runtime();
    return r ? r->session_manager() : nullptr;
  }

  Device BuildDevice(const std::string& device_id,
                     const std::string& device_name,
                     const std::string& platform) {
    Device device;
    if (host_) {
      device = host_->device();
    }
    if (!device_id.empty()) {
      device.id = device_id;
    }
    if (!device_name.empty()) {
      device.name = device_name;
    }
    if (!platform.empty()) {
      device.platform = platform;
    }
    if (device.platform.empty()) {
      device.platform = "windows";
    }
    return device;
  }

  mojo::Receiver<velo::mojom::VeloUi> receiver_;
  raw_ptr<VeloWindowsRuntimeHost> host_;
};

VeloUIController::VeloUIController(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui, /*enable_chrome_send=*/false) {
  content::BrowserContext* browser_context =
      web_ui->GetWebContents()->GetBrowserContext();
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(browser_context, kHost);
  SetTrustedWebUiCsp(source);
  source->AddResourcePaths(kVeloUiResources);
  source->SetDefaultResource(IDR_VELO_UI_INDEX_HTML);
}

VeloUIController::~VeloUIController() = default;

void VeloUIController::BindInterface(
    mojo::PendingReceiver<velo::mojom::VeloUi> receiver) {
  handler_ = std::make_unique<VeloUiPageHandler>(std::move(receiver),
                                                 GetRuntimeHost());
}

WEB_UI_CONTROLLER_TYPE_IMPL(VeloUIController)

VeloUIConfig::VeloUIConfig()
    : content::DefaultWebUIConfig<VeloUIController>(content::kChromeUIScheme,
                                                    kHost) {}

}  // namespace velo::windows
