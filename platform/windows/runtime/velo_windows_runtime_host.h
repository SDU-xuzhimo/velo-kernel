// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_PLATFORM_WINDOWS_RUNTIME_VELO_WINDOWS_RUNTIME_HOST_H_
#define VELO_PLATFORM_WINDOWS_RUNTIME_VELO_WINDOWS_RUNTIME_HOST_H_

#include <memory>
#include <string>

#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/gfx/native_ui_types.h"
#include "velo/core/services/event/event_dispatcher.h"
#include "velo/core/services/identity/device.h"
#include "velo/platform/windows/dialogs/velo_windows_file_dialog.h"
#include "velo/platform/windows/mojom/velo_ui.mojom.h"

namespace content {
class BrowserContext;
}

namespace velo {

class VeloNetworkService;
class VeloRuntime;

}  // namespace velo

namespace velo::windows {

// Owns the Windows-side VeloRuntime and bridges EventDispatcher events to the
// chrome://velo WebUI Mojo observer.
class VeloWindowsRuntimeHost : public EventSink {
 public:
  explicit VeloWindowsRuntimeHost(content::BrowserContext* browser_context);
  VeloWindowsRuntimeHost(const VeloWindowsRuntimeHost&) = delete;
  VeloWindowsRuntimeHost& operator=(const VeloWindowsRuntimeHost&) = delete;
  ~VeloWindowsRuntimeHost() override;

  void Initialize();

  VeloRuntime* runtime() { return runtime_.get(); }
  const Device& device() const { return device_; }
  VeloWindowsFileDialog& file_dialog() { return *file_dialog_; }
  gfx::NativeWindow owner_window() const { return owner_window_; }
  void set_owner_window(gfx::NativeWindow window) { owner_window_ = window; }

  void SetObserver(
      mojo::PendingRemote<velo::mojom::VeloUiObserver> observer);
  void ClearObserver();

  std::string GetBootstrapJson();
  std::string Ping(const std::string& message);

  // EventSink:
  void OnEvent(const std::string& type, const std::string& payload) override;

 private:
  void DispatchToObserver(const std::string& type,
                          const std::string& payload);
  void OnObserverDisconnected();

  std::unique_ptr<VeloRuntime> runtime_;
  std::shared_ptr<VeloNetworkService> network_service_;
  std::unique_ptr<VeloWindowsFileDialog> file_dialog_;
  scoped_refptr<base::SequencedTaskRunner> ui_task_runner_;
  mojo::Remote<velo::mojom::VeloUiObserver> observer_;
  gfx::NativeWindow owner_window_ = nullptr;
  Device device_;
  std::string base_url_;
  std::string ws_url_;

  // 必须是最后一个成员。
  base::WeakPtrFactory<VeloWindowsRuntimeHost> weak_factory_{this};
};

}  // namespace velo::windows

#endif  // VELO_PLATFORM_WINDOWS_RUNTIME_VELO_WINDOWS_RUNTIME_HOST_H_
