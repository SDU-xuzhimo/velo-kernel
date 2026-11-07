// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/browser/webui/velo_diagnostics_ui.h"

#include <string>
#include <utility>

#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "velo/grit/velo_diagnostics_resources.h"
#include "velo/grit/velo_diagnostics_resources_map.h"

namespace velo {

class VeloDiagnosticsImpl : public mojom::Diagnostics {
 public:
  explicit VeloDiagnosticsImpl(
      mojo::PendingReceiver<mojom::Diagnostics> receiver)
      : receiver_(this, std::move(receiver)) {}

  // mojom::Diagnostics:
  void GetSnapshot(GetSnapshotCallback callback) override {
    LOG(INFO) << "[velo.chromium] diagnostics GetSnapshot";
    base::Value::Dict snapshot;
    snapshot.Set("app", "velo");
    snapshot.Set("stage", 4);
    snapshot.Set(
        "snapshot_ms",
        static_cast<double>(base::Time::Now().InMillisecondsSinceUnixEpoch()));
    std::string json;
    base::JSONWriter::Write(snapshot, &json);
    std::move(callback).Run(std::move(json));
  }

  void Ping(const std::string& message, PingCallback callback) override {
    LOG(INFO) << "[velo.chromium] diagnostics Ping: " << message;
    std::move(callback).Run("pong:" + message);
  }

  void Subscribe(
      mojo::PendingRemote<mojom::DiagnosticsObserver> observer) override {
    LOG(INFO) << "[velo.chromium] diagnostics Subscribe";
    observer_.Bind(std::move(observer));
    // 立即推一条，证明 browser -> page 方向可用。
    observer_->OnEvent("diagnostics.ready", "{\"message\":\"subscribed\"}");
  }

 private:
  mojo::Receiver<mojom::Diagnostics> receiver_;
  mojo::Remote<mojom::DiagnosticsObserver> observer_;
};

VeloDiagnosticsUI::VeloDiagnosticsUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui, /*enable_chrome_send=*/false) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), "velo-diagnostics");
  source->AddResourcePaths(kVeloDiagnosticsResources);
  source->SetDefaultResource(IDR_VELO_DIAGNOSTICS_DIAGNOSTICS_HTML);
}

VeloDiagnosticsUI::~VeloDiagnosticsUI() = default;

void VeloDiagnosticsUI::BindInterface(
    mojo::PendingReceiver<mojom::Diagnostics> receiver) {
  impl_ = std::make_unique<VeloDiagnosticsImpl>(std::move(receiver));
}

WEB_UI_CONTROLLER_TYPE_IMPL(VeloDiagnosticsUI)

VeloDiagnosticsUIConfig::VeloDiagnosticsUIConfig()
    : content::DefaultWebUIConfig<VeloDiagnosticsUI>(
          content::kChromeUIScheme,
          "velo-diagnostics") {}

}  // namespace velo
