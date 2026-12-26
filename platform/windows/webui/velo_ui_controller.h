// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_WEBUI_VELO_UI_CONTROLLER_H_
#define VELO_PLATFORM_WINDOWS_WEBUI_VELO_UI_CONTROLLER_H_

#include <memory>

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/webui/mojo_web_ui_controller.h"
#include "velo/platform/windows/mojom/velo_ui.mojom.h"

namespace velo::windows {

class VeloUiPageHandler;

// chrome://velo/ 控制器：注册数据源与 Mojo 接口。
class VeloUIController : public ui::MojoWebUIController {
 public:
  explicit VeloUIController(content::WebUI* web_ui);
  VeloUIController(const VeloUIController&) = delete;
  VeloUIController& operator=(const VeloUIController&) = delete;
  ~VeloUIController() override;

  void BindInterface(mojo::PendingReceiver<velo::mojom::VeloUi> receiver);

 private:
  std::unique_ptr<VeloUiPageHandler> handler_;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class VeloUIConfig : public content::DefaultWebUIConfig<VeloUIController> {
 public:
  VeloUIConfig();
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_WEBUI_VELO_UI_CONTROLLER_H_
