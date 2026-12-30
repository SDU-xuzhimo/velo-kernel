// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/webui/velo_ui_controller.h"

#include <memory>
#include <string>
#include <utility>

#include "base/base64.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/gfx/codec/png_codec.h"
#include "velo/app/runtime/velo_runtime.h"
#include "velo/core/services/identity/device.h"
#include "velo/platform/windows/dialogs/velo_windows_file_dialog.h"
#include "velo/platform/windows/embedder/velo_windows_browser_main_parts.h"
#include "velo/platform/windows/embedder/velo_windows_content_browser_client.h"
#include "velo/platform/windows/embedder/velo_windows_paths.h"
#include "velo/platform/windows/runtime/velo_windows_runtime_host.h"
#include "velo/platform/windows/velo_windows_window.h"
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

VeloWindowsWindow* GetOwnerWindow() {
  VeloWindowsBrowserMainParts* parts =
      VeloWindowsContentBrowserClient::GetBrowserMainParts();
  return parts ? parts->window() : nullptr;
}

}  // namespace

class VeloUiPageHandler : public velo::mojom::VeloUi {
 public:
  explicit VeloUiPageHandler(VeloWindowsRuntimeHost* host) : host_(host) {}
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

  void ClipboardWriteText(const std::string& text,
                          ClipboardWriteTextCallback callback) override {
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteText(base::UTF8ToUTF16(text));
    std::move(callback).Run(true);
  }

  void ClipboardWriteImagePng(const std::string& base64_png,
                              ClipboardWriteImagePngCallback callback) override {
    std::string png;
    if (!base::Base64Decode(base64_png, &png) || png.empty()) {
      std::move(callback).Run(false);
      return;
    }
    const SkBitmap bitmap = gfx::PNGCodec::Decode(base::as_byte_span(png));
    if (bitmap.empty()) {
      std::move(callback).Run(false);
      return;
    }
    ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
    writer.WriteImage(bitmap);
    std::move(callback).Run(true);
  }

  void SavePastedImage(const std::string& base64_png,
                       SavePastedImageCallback callback) override {
    std::string png;
    if (!base::Base64Decode(base64_png, &png) || png.empty()) {
      std::move(callback).Run(std::string());
      return;
    }
    const base::FilePath temp_dir =
        GetVeloUserDataDir().Append(FILE_PATH_LITERAL("temp"));
    if (!base::CreateDirectory(temp_dir)) {
      std::move(callback).Run(std::string());
      return;
    }
    const base::FilePath path = temp_dir.AppendASCII(
        "pasted-" + base::UnguessableToken::Create().ToString() + ".png");
    if (!base::WriteFile(path, png)) {
      std::move(callback).Run(std::string());
      return;
    }
    std::move(callback).Run(path.AsUTF8Unsafe());
  }

  void DeleteTempFile(const std::string& path) override {
    if (!path.empty()) {
      base::DeleteFile(base::FilePath::FromUTF8Unsafe(path));
    }
  }

  void WindowMinimize() override {
    if (auto* window = GetOwnerWindow()) {
      window->Minimize();
    }
  }

  void WindowToggleMaximize(WindowToggleMaximizeCallback callback) override {
    VeloWindowsWindow* window = GetOwnerWindow();
    const bool maximized = window && window->ToggleMaximize();
    std::move(callback).Run(maximized);
  }

  void WindowClose() override {
    if (auto* window = GetOwnerWindow()) {
      window->Close();
    }
  }

  void WindowHideToTray() override {
    if (auto* window = GetOwnerWindow()) {
      window->HideToTray();
    }
  }

  void WindowQuit() override {
    if (auto* window = GetOwnerWindow()) {
      window->Quit();
    }
  }

  void WindowStartDrag() override {
    if (auto* window = GetOwnerWindow()) {
      window->StartDrag();
    }
  }

  void WindowIsMaximized(WindowIsMaximizedCallback callback) override {
    VeloWindowsWindow* window = GetOwnerWindow();
    std::move(callback).Run(window && window->IsMaximizedWindow());
  }

  void RestoreSession() override {
    if (auto* r = runtime()) {
      r->RestoreSession();
    }
  }

  void Login(const std::string& username,
             const std::string& password,
             const std::string& device_id,
             const std::string& device_name,
             const std::string& platform) override {
    if (auto* r = runtime()) {
      r->Login(username, password,
               BuildDevice(device_id, device_name, platform));
    }
  }

  void Register(const std::string& username,
                const std::string& password,
                const std::string& device_id,
                const std::string& device_name,
                const std::string& platform) override {
    if (auto* r = runtime()) {
      r->Register(username, password,
                  BuildDevice(device_id, device_name, platform));
    }
  }

  void Logout() override {
    if (auto* r = runtime()) {
      r->Logout();
    }
  }

  void LoadSessions() override {
    if (auto* r = runtime()) {
      r->LoadSessions();
    }
  }

  void RevokeSession(const std::string& session_id) override {
    if (auto* r = runtime()) {
      r->RevokeSession(session_id);
    }
  }

  void LogoutAll() override {
    if (auto* r = runtime()) {
      r->LogoutAll();
    }
  }

  void ChangePassword(const std::string& old_password,
                      const std::string& new_password) override {
    if (auto* r = runtime()) {
      r->ChangePassword(old_password, new_password);
    }
  }

  void UpdateProfile(const std::string& display_name,
                     const std::string& avatar_file_id) override {
    if (auto* r = runtime()) {
      r->UpdateProfile(display_name, avatar_file_id);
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

  void JoinVoice(const std::string& channel_id) override {
    if (auto* r = runtime()) {
      r->JoinVoice(channel_id);
    }
  }

  void LeaveVoice() override {
    if (auto* r = runtime()) {
      r->LeaveVoice();
    }
  }

  void SetVoiceMuted(bool muted) override {
    if (auto* r = runtime()) {
      r->SetVoiceMuted(muted);
    }
  }

  void SetVoiceDeafened(bool deafened) override {
    if (auto* r = runtime()) {
      r->SetVoiceDeafened(deafened);
    }
  }

  void SetVoiceInputVolume(double volume) override {
    if (auto* r = runtime()) {
      r->SetVoiceInputVolume(volume);
    }
  }

  void SetVoiceOutputVolume(double volume) override {
    if (auto* r = runtime()) {
      r->SetVoiceOutputVolume(volume);
    }
  }

  void SetVoiceAudioInterrupted(bool interrupted) override {
    if (auto* r = runtime()) {
      r->SetVoiceAudioInterrupted(interrupted);
    }
  }

  void SetVoiceParticipantVolume(const std::string& user_id,
                                 double volume) override {
    if (auto* r = runtime()) {
      r->SetParticipantVolume(user_id, volume);
    }
  }

  void ServerMuteVoice(const std::string& target_user_id,
                       bool muted) override {
    if (auto* r = runtime()) {
      r->ServerMuteVoice(target_user_id, muted);
    }
  }

  void GetVoiceStateJson(GetVoiceStateJsonCallback callback) override {
    auto* r = runtime();
    std::move(callback).Run(
        r ? r->GetVoiceStateJson() : std::string("{\"state\":\"idle\"}"));
  }

  void PickUploadFile(PickUploadFileCallback callback) override {
    if (!host_) {
      std::move(callback).Run(std::string("{}"));
      return;
    }
    host_->file_dialog().PickUploadFile(
        host_->owner_window(),
        base::BindOnce(
            [](PickUploadFileCallback callback, PickedUploadFile picked) {
              base::Value::Dict value;
              if (!picked.path.empty()) {
                value.Set("path", picked.path);
                value.Set("name", picked.name);
                value.Set("mime", picked.mime);
                value.Set("size_bytes",
                          static_cast<double>(picked.size_bytes));
              }
              std::string json;
              base::JSONWriter::Write(value, &json);
              std::move(callback).Run(std::move(json));
            },
            std::move(callback)));
  }

  void StartUpload(const std::string& file_path,
                   const std::string& display_name,
                   const std::string& mime,
                   StartUploadCallback callback) override {
    int64_t upload_id = 0;
    if (auto* r = runtime()) {
      const base::FilePath path = base::FilePath::FromUTF8Unsafe(file_path);
      int64_t size = base::GetFileSize(path).value_or(0);
      std::string name = display_name;
      if (name.empty()) {
        name = path.BaseName().AsUTF8Unsafe();
      }
      std::string resolved_mime = mime;
      if (resolved_mime.empty()) {
        resolved_mime = "application/octet-stream";
      }
      upload_id = static_cast<int64_t>(r->StartUpload(
          file_path, name, resolved_mime, std::string(), size));
    }
    std::move(callback).Run(upload_id);
  }

  void RetryUpload(int64_t upload_id) override {
    if (auto* r = runtime()) {
      r->RetryUpload(static_cast<uint64_t>(upload_id));
    }
  }

  void CancelUpload(int64_t upload_id) override {
    if (auto* r = runtime()) {
      r->CancelUpload(static_cast<uint64_t>(upload_id));
    }
  }

  void PickSaveFile(const std::string& default_name,
                    PickSaveFileCallback callback) override {
    if (!host_) {
      std::move(callback).Run(std::string());
      return;
    }
    host_->file_dialog().PickSaveFile(
        host_->owner_window(), default_name,
        base::BindOnce(
            [](PickSaveFileCallback callback, std::string path) {
              std::move(callback).Run(path);
            },
            std::move(callback)));
  }

  void StartCachedDownload(const std::string& file_id,
                           const std::string& variant,
                           StartCachedDownloadCallback callback) override {
    int64_t download_id = 0;
    if (auto* r = runtime()) {
      download_id = static_cast<int64_t>(
          r->StartCachedDownload(file_id, variant.empty() ? "original"
                                                          : variant));
    }
    std::move(callback).Run(download_id);
  }

  void StartFileDownload(const std::string& file_id,
                         const std::string& content_url,
                         const std::string& display_name,
                         const std::string& mime,
                         const std::string& kind,
                         const std::string& sha256,
                         int64_t size_bytes,
                         const std::string& destination_path,
                         StartFileDownloadCallback callback) override {
    int64_t download_id = 0;
    if (auto* r = runtime()) {
      download_id = static_cast<int64_t>(r->StartDownload(
          file_id, content_url, display_name, mime, kind, sha256, size_bytes,
          destination_path, /*cache=*/false));
    }
    std::move(callback).Run(download_id);
  }

  void RetryDownload(int64_t download_id) override {
    if (auto* r = runtime()) {
      r->RetryDownload(static_cast<uint64_t>(download_id));
    }
  }

  void CancelDownload(int64_t download_id) override {
    if (auto* r = runtime()) {
      r->CancelDownload(static_cast<uint64_t>(download_id));
    }
  }

  void ClearDownloadCache() override {
    if (auto* r = runtime()) {
      r->ClearDownloadCache();
    }
  }

  void OpenLocalPath(const std::string& path) override {
    VeloWindowsFileDialog::OpenLocalPath(path);
  }

  void ReadImageFileAsDataUrl(
      const std::string& path,
      ReadImageFileAsDataUrlCallback callback) override {
    std::string data_url;
    if (!path.empty()) {
      const base::FilePath file_path = base::FilePath::FromUTF8Unsafe(path);
      std::string contents;
      constexpr size_t kMaxImageBytes = 64 * 1024 * 1024;
      if (base::ReadFileToStringWithMaxSize(file_path, &contents,
                                            kMaxImageBytes) &&
          !contents.empty()) {
        std::string mime;
        const std::string_view bytes(contents);
        if (bytes.size() >= 8 && bytes.substr(0, 8) == "\x89PNG\r\n\x1a\n") {
          mime = "image/png";
        } else if (bytes.size() >= 3 &&
                   static_cast<unsigned char>(bytes[0]) == 0xFF &&
                   static_cast<unsigned char>(bytes[1]) == 0xD8 &&
                   static_cast<unsigned char>(bytes[2]) == 0xFF) {
          mime = "image/jpeg";
        } else if (bytes.size() >= 6 &&
                   (bytes.substr(0, 6) == "GIF87a" ||
                    bytes.substr(0, 6) == "GIF89a")) {
          mime = "image/gif";
        } else if (bytes.size() >= 12 && bytes.substr(0, 4) == "RIFF" &&
                   bytes.substr(8, 4) == "WEBP") {
          mime = "image/webp";
        }
        if (!mime.empty()) {
          data_url =
              "data:" + mime + ";base64," + base::Base64Encode(contents);
        }
      }
    }
    std::move(callback).Run(std::move(data_url));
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
  mojo::MakeSelfOwnedReceiver(
      std::make_unique<VeloUiPageHandler>(GetRuntimeHost()),
      std::move(receiver));
}

WEB_UI_CONTROLLER_TYPE_IMPL(VeloUIController)

VeloUIConfig::VeloUIConfig()
    : content::DefaultWebUIConfig<VeloUIController>(content::kChromeUIScheme,
                                                    kHost) {}

}  // namespace velo::windows
