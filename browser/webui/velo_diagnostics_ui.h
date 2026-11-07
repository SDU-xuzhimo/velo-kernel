// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_BROWSER_WEBUI_VELO_DIAGNOSTICS_UI_H_
#define VELO_BROWSER_WEBUI_VELO_DIAGNOSTICS_UI_H_

#include <memory>

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "velo/mojom/diagnostics.mojom.h"

namespace velo {

class VeloDiagnosticsImpl;

// chrome://velo-diagnostics/ 的控制器。页面通过 Mojo 调用
// velo::mojom::Diagnostics。
class VeloDiagnosticsUI : public ui::MojoWebUIController {
 public:
  explicit VeloDiagnosticsUI(content::WebUI* web_ui);
  VeloDiagnosticsUI(const VeloDiagnosticsUI&) = delete;
  VeloDiagnosticsUI& operator=(const VeloDiagnosticsUI&) = delete;
  ~VeloDiagnosticsUI() override;

  void BindInterface(mojo::PendingReceiver<mojom::Diagnostics> receiver);

 private:
  std::unique_ptr<VeloDiagnosticsImpl> impl_;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class VeloDiagnosticsUIConfig
    : public content::DefaultWebUIConfig<VeloDiagnosticsUI> {
 public:
  VeloDiagnosticsUIConfig();
};

}  // namespace velo

#endif  // VELO_BROWSER_WEBUI_VELO_DIAGNOSTICS_UI_H_
