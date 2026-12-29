// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/android/embedder/devtools_manager_delegate.h"

#include <memory>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "content/public/browser/android/devtools_auth.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_socket_factory.h"
#include "net/base/net_errors.h"
#include "net/socket/server_socket.h"
#include "net/socket/unix_domain_server_socket_posix.h"
#include "velo/platform/android/embedder/browser_context.h"
#include "velo/platform/android/embedder/browser_main_parts.h"
#include "velo/platform/android/embedder/content_browser_client.h"

namespace velo {

namespace {

constexpr char kDevToolsSocketName[] = "velo_devtools_remote";
constexpr int kBackLog = 10;

class UnixDomainServerSocketFactory : public content::DevToolsSocketFactory {
 public:
  UnixDomainServerSocketFactory() = default;
  UnixDomainServerSocketFactory(const UnixDomainServerSocketFactory&) = delete;
  UnixDomainServerSocketFactory& operator=(
      const UnixDomainServerSocketFactory&) = delete;

 private:
  std::unique_ptr<net::ServerSocket> CreateForHttpServer() override {
    std::unique_ptr<net::UnixDomainServerSocket> socket(
        new net::UnixDomainServerSocket(
            base::BindRepeating(&content::CanUserConnectToDevTools),
            /*use_abstract_namespace=*/true));
    if (socket->BindAndListen(kDevToolsSocketName, kBackLog) != net::OK)
      return nullptr;
    return std::move(socket);
  }

  std::unique_ptr<net::ServerSocket> CreateForTethering(
      std::string* out_name) override {
    return nullptr;
  }
};

}  // namespace

VeloDevToolsManagerDelegate::VeloDevToolsManagerDelegate() = default;
VeloDevToolsManagerDelegate::~VeloDevToolsManagerDelegate() = default;

content::BrowserContext*
VeloDevToolsManagerDelegate::GetDefaultBrowserContext() {
  VeloBrowserMainParts* parts = VeloContentBrowserClient::GetBrowserMainParts();
  return parts ? parts->GetBrowserContext() : nullptr;
}

void StartVeloDevToolsServer(content::BrowserContext* browser_context) {
  content::DevToolsAgentHost::StartRemoteDebuggingServer(
      std::make_unique<UnixDomainServerSocketFactory>(),
      browser_context->GetPath(), base::FilePath());
}

void StopVeloDevToolsServer() {
  content::DevToolsAgentHost::StopRemoteDebuggingServer();
}

}  // namespace velo
